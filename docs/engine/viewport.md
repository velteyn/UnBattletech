# Engine: Viewport & Rendering Workflow

> Subsystem C of the [engine recovery plan](README.md). Consolidated from the Reko
> decompilation (`fn1F3D_*`, `fn207F_*`) plus the existing notes in
> [`../story/story-system.md`](../story/story-system.md). The renderer primitives are
> **shared with Mines of Titan** (see [`fingerprint-mines-of-titan.md`](fingerprint-mines-of-titan.md)).

## Verified rendering model (2026-12-17; live + static)

**Runtime segments/selectors.** The game runs with:
- `0x3858` = UI/viewport globals (`w4FBA` at `0x4FBA`, `w4FBC` at `0x4FBC`, mask/shift tables).
- `0x1DE9` (Reko `246C`) = renderer data/config segment: font `A661`, staging
  `244B..A3CB` (0x7D00 = 32000 B), render-mode word `tB764`, blitter context
  `B78A..B79E`, cursor/tile buffers.
- `0x2A0F` = game state.
- The selector table at `DS:0x53A0` holds current segment words (live:
  `53A0=3858`, `53A2=1DE9`, `53A4=2A0F`, `53A6=2A0F`, `53A8=3858`; boot uses
  `5408=3858`, `540A/540C=2A0F`, `53E8=3858`). `w4FBA` is **`0x3858:0x4FBA`**
  (NOT `0x569E:0x00FD`; live `0x569E:0x00FD` is 0 because `[0x569E]` is a
  selector word holding `0x2A0F`).

**Code address check.** File ↔ runtime: `runtime_phys = file - 0x1C30`
(`fn1F3D_06C3` file `0x1AE93` = runtime `0x19263`; verified bytes
`33 c0 9a dc 2f 7f 18 ...`). Always confirm a routine with its bytes; Reko
segment labels are not a uniform linear map.

**VRAM window.** The graphics aperture is physical `0xA0000-0xAFFFF` (64 KB,
segment `A000`), organised as **4 bit-planes sharing every byte offset**.
The CPU sees one selected plane at a time: VGA Graphics Controller index 4
(Read Map Select) chooses the plane returned by reads (`GC[4]=0..3`); the
sequencer map mask selects planes on writes. Live proof (paused Spice86, EGA
mode 0Dh): setting `GC[4]=0..3`, reading 64 KB per plane and recombining
`index = Σ((plane[p]>>bit)&1)<<p` reproduces the MCP 320×200 screenshot
**64000/64000 pixels exactly**. Reads without selecting a plane return only
the selected plane — earlier notes saw one plane and wrongly assumed the
others were zero.

Each logical page is 8 KB (`0x2000`) per plane = 40 B/row × 200 rows, placed at
a different aperture offset:

| Segment | Aperture offset | Role (verified 2026-12-17) |
|---------|-----------------|-----------------------------|
| `A000` | `0x0000` | **Visible framebuffer** (4 planes, 320×200 4-bit, row stride 40 B, rows 0..199; live exact match). |
| `A400` | `0x4000` | **Tile atlas**: 256 tiles × 16×16 px × 4 bpp, 32 B/tile/plane (`A400 + tile*32 + row*2 + byte`; decoded sheet `/mnt/data/opencode/viewport-live/tiles_A400_16x16.png`). Written by tile expanders, read by painters `1B71/1BDF/1C83` via `DS=0xA400`. |
| `A800` | `0x8000` | **Staged 4-plane page**: `0260` expands 0x1F40 nibble-packed bytes from render staging `1DE9:244B` into it; `1F3D:0086` (adapter-2 path) blits it full-screen to `A000` via `245C`. Also read by `0313` (8×8 planar cell extractor). |
| `AC00` | `0xC000` | **Map composition page** (4 planes): `207F:18EF` composes the 13 rows × 13 full 16×16 tiles + half-width side byte viewport into `ES=AC00`; `1F3D:06C3` → `245C` commits it to `A000`. Live plane dump shows the full-colour world map (`/mnt/data/opencode/viewport-live/page3_AC00.png`). |
| `B800` | — | CGA/Text-mode path only (invisible in EGA mode 0Dh; live `B800` zero). |

**No per-plane `+0x2000` layout**: plane p is not stored at `offset + p*0x2000`
in the CPU address space; all four planes sit at the same aperture offset and
are selected through VGA registers. The "odd/even 0x2000 bank" arithmetic in
the low-level routines is a *row-addressing* step within a plane, not a
separate plane pointer.

For non-2 render modes (`tB764` 0/1/3), composition is **not** in VRAM pages:
`18EF` fills the render-segment RAM staging plane at `1DE9:244B` (4-bpp
nibble-packed 160 B/row for mode 3), and the adapter commit (`1D3A`/`1CB8`)
converts it to the output adapter format. `AC00` 4-plane composition is the
`tB764==2` (EGA/VGA 16-color) path only.

**Screen geometry.** 320×200, 40 bytes/row (8 px/byte). The map composition
uses columns **13..39** = 27 bytes = 216 px (`x=104..319`; `18EF` starts
`DI=0x0D`, draws 13 tiles × 2 bytes; commit `06C3` passes `srcX=0x0D`,
`width=0x1B=27`). Columns 0..12 = 13 bytes = **104 px** are the left panel
(`x=0..103`), not 80 px. `0x50` (80) is the `0163` decode width used only in
the `w4FBA==0` CGA path, not the panel pixel width.

**Render mode (`tB764`, render seg `0x1DE9`).** Set only by `207F:2CE1`
(`mov [B764],ax`); `0DAB:0C8F` sets it from `w4FBA`, and `0D27` temporarily
sets 1/0 around the CGA title path. Live EGA session: `w4FBA=2`, `tB764=2`.
`24D7` dispatch:
- `0`: CGA 2-bpp path (B800, 0x50 limit, row/plane parity split at 0x2000);
- `1`: Tandy/4-plane path (0xA0 limit);
- **`2` (current EGA/VGA 320×200×16)**: 0x28×0xC8 limit, 4-plane latch copy
  (`GC=0x0105` = **write mode 1** — data `0x01`; the earlier doc label
  "write mode 2" was wrong);
- other (`3`, MCGA/mode 13h): 320-byte-row linear copy (0x140 width, `rep movsw`)
  from the render-segment staging buffer; see live mode-13h path below.

**Live adapter matrix (fresh Spice86 boots, 2026-12-17; script/artifacts
`/mnt/data/opencode/viewport-live/adapter_matrix.py` + `adapter_matrix.json`):**
- prompt key 1 → `w4FBA=0`, `tB764=0`, BIOS video mode **0x04** (CGA 320×200 4-color);
- prompt key 2 (Tandy) → raw `w4FBA=0x32` at the text prompt, then after the
  drive prompt the game calls BIOS INT 10h **set video mode 0x09** (Tandy
  320×200 16-color). Spice86 aborts in `VgaFunctionality.GetVideoMode` with
  `Unknown mode (Parameter 'modeId') Actual value was 9` (emulator does not
  implement mode 09h), so no Tandy runtime capture is possible here; the game
  path itself is confirmed. Log: `/tmp/opencode/emu-tandy.out` (run at
  2026-12-17 14:47); script `/mnt/data/opencode/viewport-live/tandy_retry.py`.
- prompt key 3 → `w4FBA=2`, `tB764=2`, mode **0x0D** (EGA 320×200 16-color; title
  captured, planes/model verified above);
- prompt key 4 → `w4FBA=3`, `tB764=3`, mode **0x13** (VGA 320×200 256-color).

So `tB764` tracks the boot adapter after title setup; the old "2=VGA text" label
was wrong — value 2 is the 16-color EGA/VGA planar path.

**Live MCGA/mode-13h path (`w4FBA=3`, `tB764=3`, verified 2026-12-17 on the world
map; artifacts `mode13_shot2.png`, `mode13_fb.bin`, `mode13_staging.bin`,
`mode13_palette.json`):**
- `18EF` takes the **non-VGA branch**: `ES=DS=render seg 0x1DE9`, `DI=0x247F`
  (`244B+0x34`), default strides `A452=8`, `A454=0x994`, `A456=0x494`; painters
  `1BFC/1B94/1B1A` read source segment `[0270]` and compose a **4-bpp nibble-packed
  160 B/row × 200 = 32000 B staging image** into render-seg `244B..A3CB`.
- `06C3` (adapter 3) calls **`207F:1D3A`**: source `DS=render seg`, `SI=244B+0x34`,
  destination `ES=A000` mode-13h linear, `DI=0x68` (104), 200 rows; consumes
  108 source bytes/row (216 px) and expands every nibble to one mode-13h byte:
  `lodsw; dh=ah; ah=al; and ax,0x0FF0; stosw` twice → for source bytes `L,H`,
  outputs bytes `[L&0xF0, L&0x0F, H&0xF0, H&0x0F]`; `DI+=0x68` after each 216-byte
  row returns to next row x=104. Source row advance = 108 consumed + 52 pad = 160.
- Live palette (DAC 0..63): entries `0x00..0x0F` are the 16 EGA colours,
  `0x10..0x1F` a grayscale ramp, and `0x20,0x30..0xF0` duplicate entries
  `0x02,0x03..0x0F` (`0x10` black like `0x01`), so the nibble-expansion bytes
  resolve to the intended colours. Reconstructing the 64000-byte linear frame
  with palette `round(v*255/63)` matches the MCP screenshot **64000/64000**.
- Left 104 px are left untouched by `1D3A` (drawn by separate panel/overlay
  paths); `A000` mode-13h framebuffer values in the map region include both
  nibble forms, and later sprite/text overlays are drawn on top.

**Blitter (`207F:24D7`, via `245C`).** `245C(srcOff,srcSeg,dstOff,dstSeg,x,y,w,h)`
stores the 8 args into `B78A..B79C` (scaling x/y/w/h by mode: mode2 ×1, mode0
×2, mode1 ×4, mode3 ×8) and calls `24D7`. Mode 2 clamps w≤40, h≤200, sets
`GC[5]=0x01` (write mode 1), then `rep movsb`: reads of the source VRAM load
all four latches, writes store them to dest → a 4-plane rectangle copy.
`1F3D:06C3` calls `245C(0,AC00,0,A000,0x0D,0,0x1B,200)` every frame:
AC00 cols 13..39 → A000 cols 13..39. **Live proof on the world-map screen
2026-12-17:** all 4 planes × 200 rows × 27 bytes are byte-identical
(21600/21600) while `w014A=1`; the whole 320×200 screen matches the MCP
screenshot 64000/64000 pixels. `1F3D:0086` calls `245C(0,A800,0,A000,x,y,w,h)`
for loaded images.

**Map composer (`207F:18EF`).** Sets `GC[5]=0x02` (write mode 2) and
`GC[8]=0x00`; cursor-derived tile-index math (`[09ED]`); 13 columns × 12 rows
of 16×16 tiles composed into `ES=AC00` (`DI=0x0D`, `A452=2` B/tile column,
`A454=0x265`, `A456=0x125`; top/body/side painters `1ACE`/`1AF4`/`1AA8` →
`1BDF`/`1B71`/`1C83`, reading `DS=A400` and copying via `movsb`). The source
reads load latches; the mask-0 write-mode-2 writes complete a 4-plane copy
into AC00. Edge flags `A44F/A450/A451` select half tiles.

**Exact 18EF call counts (static, resolved 2026-12-17):** map region is always
216 px wide × 200 px tall = (8 + 13×16) × (8 + 12×16). Cursor X parity chooses
one half-width side column per row: X odd → left `1AA8` then 13×`1AF4`; X even
→ 13×`1AF4` then right `1AA8` (so each row = 13 full tiles + 1 side tile).
Cursor Y parity chooses the 8-px top partial row: Y odd → top row of
13×`1ACE` + side, then 12 full body rows; Y even → 12 full body rows, then an
8-px bottom partial row (`A44F=1` halves `1B71` from 16 to 8 rows). Per
`18EF` invocation: **182 tile-painter calls** = 156 `1AF4` body calls + 12
`1AA8` body-row side calls + 13 partial-row calls + 1 partial-row side call;
in mode 2 that is **`1C83` exactly 13 times** (once per row, every row has one
left/right side), `1B71` 156 or 169 times, `1BDF` 13 or 0 times. Each `1C83`
side tile writes an 8×16 half-column (or 8×8 when `A44F=1`) with source stride
2 bytes and dest row stride 40. There is **no** standalone viewport struct or
push/pop primitive: `0x246C` is scattered renderer globals in one private data
segment; the only rect context is `B78A..B79C` set per call. (`fn207F_1B80`
does not exist.)

**Image/asset page pipeline.** Asset → `063B` load to `3092` → `049D` decode
via `22F8`/`2368` into `1DE9:244B` (32000 B nibble-packed) → (adapter 2)
`0260` expands 0x1F40 bytes to `A800` 4 planes → `1F3D:0086` blits `A800` →
`A000` via `245C`. Text overlay `1E56:03F5` → `1F3D:00D5` → `2251` writes
directly to `A000` and bypasses AC00. `207F:0313` extracts 8×8 planar cells
from `A800` (read map select 0..3, four `stosb` per row).

**Text.** Font = 256×8 B at render-seg `A661` (`1DE9:A661`; runtime-built),
glyph rows MSB-first; dispatcher `1F3D:00D5` picks `21A8/2209/2251/22A5` by
adapter; `2251` (w4FBA=2) writes directly to A000 using write mode 2.

## Model (legacy summary)

The engine draws through a **mode-selected viewport**. The global word `w4FBA` (0–3)
is the **boot-time graphics-adapter index**, answered at the adapter prompt
(keys `1`–`4`): `0` = CGA/64K EGA, `1` = Tandy 1000, `2` = 256K EGA/VGA, `3` = MCGA.
It is written **only in the `0D27` boot chain** (3 sites, verified by exhaustive
write-grep over all segments): raw ASCII stored with a `0x31`–`0x34` range check
(`0D27:0067`), normalized in place via `-= 0x31` (`0D27:0152`), then set `1` and back
to `0` around the title display (`0D27:0355/038B` with `207F:2CE1` mode-set calls).
**It never changes during gameplay** — observed constant `2` across a full live
session (EGA answer). Dynamic screen updates use painter calls/commit instead.

| `w4FBA` (adapter) | Per-frame `06C3` branch | Paint target |
|-------------------|------------------------|--------------|
| 0 (CGA/64K EGA) | `1CB8` planar branch (`tB764==0` CGA sub-branch) | `B800` text/GRA VRAM (visible on CGA) |
| 1 (Tandy) | `1CB8` | `B800` |
| 2 (EGA/VGA) | `245C` right-region commit | `AC00` composition → `A000` visible |
| 3 (MCGA) | `1D3A` narrow border | `A000` |

`w4FBC` is a flag read only in `1F3D:049D`'s `w4FBA==0` decode tail (see below);
it is not a general viewport-struct flag.

## Period advertisement reference

`advert-1988-viewport-modes.png` (a contemporary magazine ad, released as
public advertising at the time — kept as a layout reference with no
reproducibility concerns given its age and purpose) shows all five screen regions in one composite,
matching the layout decoded above:

- Left column: portrait/dialogue panel over cockpit view = the
  left-panel region (13 columns × 8 px = 104 px; see verified geometry above).
- Center: large tactical map (green field, buildings, units) = the
  world/local-tiles viewport (modes 0/1, 240×192 + borders).
- Right column: bank interior (ComStar-style, columns + NPCs) over a
  mech/pilot wreck scene = building interiors and cinematic screens
  (ENDME fractured-mech discovery style).

It corroborates the fixed left-panel + central-viewport split (narrowed only
via `w4FBC`) rather than a free-floating window system.

## Per-mode parameter tables

`fn1F3D_03EB` (horizontal span, args `(y, x1, x2, color)`) adapts fills to each
mode's pixel packing via three lookup tables indexed by `w4FBA`:

- `a4FC4[w4FBA]` — X alignment mask (`test x, a4FC4[mode]`; live `[3,1,7,0]`)
- `a4FCC[w4FBA]` — end-X mask (`x2 & a4FCC[mode]`; live `[0x1FC,0x1FE,0x1F8,0x1FF]`)
- `a4FD4[w4FBA]` — shift amount (`span >> a4FD4[mode]`, skipped when mode==3;
  live `[2,1,3]`, 3 words only)

(The Reko `ds` offsets are `0x4FC4`/`0x4FCC`/`0x4FD4`, adjacent to `w4FBA` at
`0x3858:0x4FBA`; live table bytes verified 2026-12-17.)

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
- **2** → `fn207F_245C(0, 0xAC00, 0, 0xA000, 0x0D, 0, 0x1B, 200)` — commit of
  AC00 cols 13..39 (27 bytes = 216 px) into the visible framebuffer A000
- **3** → `fn207F_1D3A` — narrow left border (`SEQ(al,al)&0x0FF0` expansion)

`w4FBC` (`0x3858:0x4FBC`) is **read only** in `1F3D:049D` (two sites): when
`w4FBA==0` it selects the `0163` decode width `0x50` (80) vs `0x04` (4) and
optionally runs `01D7`. It is written at combat/building/menu transitions, but
it is not a global viewport-layout flag; in the live EGA session `w4FBC=1`
while the visible left panel remained 104 px. **Closed 2026-12-17:** its only effect is
selecting the CGA `0163` decode width (and optional `01D7` 4-px strip) on `w4FBA==0`;
it is inert on EGA/VGA/Tandy.

## Rendering pipeline (3 passes)

1. **Right panel tiles** — `fn207F_18EF` (13 tile rows × 13 full tiles + half-width side byte, centered on cursor)
2. **Left panel border** — `fn1F3D_06C3`
3. **Text overlay** — `fn1E56_03F5`

## Shared with Mines of Titan

The renderer primitives (`fn207F_0313` planar-read blitter, the `1E56` window/text
system, `fn1F3D_031C`) are shared code with Mines of Titan. **Correction 2026-12-17:**
the `fn207F_33xx–3E..` "text/char cluster" is not a renderer/tokenizer — it is the
**MS C 5.x runtime library** (alloca/`__chkstk`, fopen/fread/fgets, heap allocator,
32-bit shift), shared because both titles were built with the same compiler runtime.
See [`fingerprint-mines-of-titan.md`](fingerprint-mines-of-titan.md).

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
| `a4FC4` (X alignment mask) | `0x4FC4` | `[0x0003, 0x0001, 0x0007, 0x0000]` (modes 0–3) |
| `a4FCC` (end-X mask) | `0x4FCC` | `[0x01FC, 0x01FE, 0x01F8, 0x01FF]` |
| `a4FD4` (shift) | `0x4FD4` | `[0x0002, 0x0001, 0x0003]` (3 words only; mode 3 skips the shift) — live 2026-12-17 + static EXE bytes (`02 00 01 00 03 00` before `Alloc too big!`) agree; old `[2,0,1,0]` value was wrong |

So the per-mode pixel-packing parameters are now known; the viewport system is fully
located at runtime.

## Remaining / notes

- The adapter index (`w4FBA`) is set at startup from the adapter prompt (keys 1–4);
  the `0↔1` write pair around the title display is the *boot* sequence (`0D27`), not
  the render pass; the `3` captured is that session's adapter answer.
- LIVE `w4FBC = 1` at capture was **not** a left-panel switch: live EGA still shows the 104-px
  panel; its only effect is the CGA `0163` decode width when `w4FBA==0`.
- Runtime-segment mapping for future work: **`runtime_linear = reko_linear − 0x6830`**
  (Reko base `0x800`, runtime base `0x17D`).

---

## Detailed rendering notes (moved from `story/story-system.md` §17.12, 2026-09-28)

### Screen Layout

The game renders at **320×200 EGA** (VGA-compatible BIOS mode 0x0D, 16 colors;
live `bt_read_video_mode` = Mode 13 decimal / 0x0D). Verified geometry and
memory layout are in **"Verified rendering model"** above; the old "80 px left
panel / odd-even plane bank at +0x2000" notes here were wrong:
- left panel occupies columns 0..12 = **104 px** (`13 × 8 px`);
- right/map region is columns 13..39 = **27 bytes = 216 px** (`x=104..319`);
- row stride is 40 bytes; 4 bit-planes share every offset, selected via VGA
  GC read map select / sequencer map mask (not stored at plane*0x2000 in CPU
  address space).

### `w4FBA` (at `0x3858:0x4FBA`; selector table `DS:0x53A0` holds `0x3858`)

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

**Adapter-specific rendering parameters** (`2CE1` sets `tB764`, usually equal
to `w4FBA`; `24D7` dispatch and `03EB` masks/shift — see verified section):
- Adapter 0: `tB764=0`, CGA 2-bpp path (B800), `a4FC4=3`, `a4FCC=0x1FC`, shift 2
- Adapter 1: `tB764=1`, Tandy/4-plane path, `a4FC4=1`, `a4FCC=0x1FE`, shift 1
- Adapter 2: `tB764=2`, EGA/VGA 320×200 4-plane path (A000/A400/A800/AC00),
  `a4FC4=7`, `a4FCC=0x1F8`, shift 3
- Adapter 3: `tB764=3`, 320-byte linear path (`a4FC4=0`, `a4FCC=0x1FF`, shift skipped)

**Font glyph table (live-verified 2026-12-13):** 256 entries × 8 B, MSB-first, `(char & 0x7F) * 8`, at render-segment offset **`0xA661`** (read by all four `207F:21A8/2209/2251/22A5` blitters via `fn1F3D_00D5` dispatch). This boot render seg = `0x1DE9` (phys `0x1DE90+0xA661 = 0x284F1`; same seg the capture harness dumps staging/AC00 from — stable across two boots; Reko's `seg246C` is link-time). EXE file has zeros there (file `0x32121`) → **runtime-populated** (771/2048 nonzero live; classic IBM 8x8 shapes verified for A/B/0/space/M/e/J/R/C/:/H/S/p/7/$//-). Dump: `/mnt/data/opencode/font_table_live.bin` (vendored in `btech-c/testdata/`). Note: AC00 is the 4-plane map composition page (not 1-bpp; see verified model above), and text bypasses it — EGA text goes direct-to-VRAM via the 2251 write-mode-2 path (reko `UNBTECH_207F.c` `fn207F_2251` + `fn1F3D_00D5` dispatch; see `btech-c/src/font.h`).

**Text path closed end-to-end (live CPU trap 2026-12-14, `00D5` entry linear `0x18C75`, found by live RAM search + disassembly-confirmed):** string far pointer arrives as 00D5 stack args `[BP+6]`=offset, `[BP+8]`=segment (`les BX,[BP-4]; inc; mov AL,ES:[BX]` advances per char; instance: `0x3858:0x5F34` = "Return to game"; also `3858:007E` "East", `3858:32DA` "C-Bills:" via the 03F5 probe). Position words `[BP+10]/[BP+0E]/[BP+0C]/[BP+0A]` (`[BP-10] = 0x140*[BP+0C]` row math, adapter-3 `0xA00` variant). w4FBA=2 live → 2251 blitter. Screenshot-measured colors: panel/menu text fg 15 white on bg 0; highlighted menu row fg 11 bright-yellow on bg 7 gray. Text BYPASSES the A000 chunky shadow (exhaustive per-(fg,bg) full-glyph search: zero matches) — direct-to-VRAM confirmed.

### `w4FBC` — transition flag read only by `049D`'s CGA decode tail

**Location**: `0x3858:0x4FBC` (the selector word at `DS:0x53E8` also holds
`0x3858`). Stored as `uint16`, values 0/1. Live EGA session value `1`.

**Verified code facts (2026-12-17):** exhaustive grep finds **only two reads**
of `4FBC`, both in `fn1F3D_049D`:
- `1F3D:04E0-04EC`: if `w4FBA==0`, choose decode width `0x50` (80) when
  `w4FBC==0`, else `0x04` (4), passed to `0163`;
- `1F3D:0513-0519`: if `w4FBC!=0`, call `01D7` (4-px strip decoder).

Writers: combat start/flow/dispatch, building entry/exit, menus, mode
transitions (083B/0DAB/135D/1467/1CD3/0800). It **does not** remap the left
panel width in general: the live EGA screen had `w4FBC=1` with a 104-px left
panel. The old claim "w4FBC narrows the left panel 80px→4px across 7+
rendering functions" conflated the CGA `0163` decode width with screen
geometry. **Closed 2026-12-17:** the flag's only effect is the CGA-only `0163`
decode width / `01D7` strip (`1F3D:049D` tail); it has no EGA gameplay layout
effect.

### Border Drawing System

Dispatched by `fn1F3D_06C3()` (segment `1F3D:06C3`), called from 16+ locations across all major rendering paths. Border graphics come from **`BTBORDER.CMP`** (DS filename at `DS:0x0CAE`, verified live at `0x3922:0x000E`): the boot/title loader (`fn0D27`, ~`0D27:0211`) loads it via the standard CMP path `fn1F3D_063B` into `3092:4614`, then `fn1F3D_049D` blits it to the render segment (link `246C`, offset `0x244B`; observed runtime `0x1DE9:0x244B` in the 2026-12-11 live session). `fn207F_1CB8` then copies the tiles to VRAM (`B800`). There is no `.TIL` file on disk and no `0x1A58` reference anywhere in the decompilation — the old "BTBORDER.TIL / 1A58 tile cache" claim was unsourced and is retired.

1. **Full border** (`fn207F_1CB8`, adapters 0/1 — CGA/Tandy; also the `else` default): decorative frame around the entire 320×200 screen. Two sub-variants by `tB764`:
   - `tB764 == 0`: standard frame, 0x1A offset, 54-byte tiles, 100-row loop
   - `tB764 != 0`: wide frame, 0x34 offset, 108-byte tiles, 50-row loop, 4 side-panel sections
2. **Narrow border** (`fn207F_1D3A`, adapter 3 — MCGA): left side border only, 200 rows × 27 words via `SEQ(al, al) & 0x0FF0` nibble expansion (~27 character columns).
3. **Right-region commit** (`fn207F_245C`, adapter 2 — EGA/VGA): args `(0x00, 0xAC00, 0x00, 0xA000, 0x0D, 0x00, 0x1B, 200)` — copies AC00 cols 13..39 (27 bytes = 216 px) into A000 (the map viewport region; not a left-panel text strip).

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
> **Corrected 2026-12-17:** `fn1F3D_049D`'s `0x50`=80 vs `0x04`=4 are the **CGA
> `0163` decode widths**, not a panel-width switch. Live EGA (`w4FBC=1`) keeps the
> fixed 104-px left panel (cols 0..12) and 216-px map region (cols 13..39). The old
> "narrow panel is 4 px / fix ViewportManager to 4/316" conclusion was a misread
> (`ViewportManager` is frozen in the Godot rebuild; the C model keeps 104/216).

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
`decompress_format_02_robust` walk (BTTITLE.CMP `0x0ab25950`). BTBORDER.CMP is
format byte 0x01 and uses `22F8` (output FNV `0x06efbe26`); the old
`0xb255aaa9` result came from a Python decoder bug that treated `0x80..0xFF`
counts as literals (see `docs/formats/file-formats.md` RLE correction). The C# `RleDecompressor.DecompressFormat01` misreads nonzero as a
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
**Second `0163` caller resolved 2026-12-17 (static):** `0800:1B3D` inside
`fn0800_1AFD` (called from `0800:48B7` and `11B8:16B2`), in the `w4FBA==0` CGA
branch after `207F:23EC` ANM-frame decode. Args: source = `[bp-6]:[bp-4]`
(decoded frame), destination `0x246C:0x336B`, `DL=0x16` (22-byte width),
`CX=0x790` (1936 count); the previous "during map entry / probable border
assembler" attribution was wrong — it is the CGA ANM-frame expansion staging. This closes Ring-3b's mechanism; the strip-extraction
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

`fn207F_18EF` (live entry `0x19FC:0x1B8AF`) paints 13 tile rows × 13 full tiles + half-width side byte (8-px partial rows by Y parity). Per-tile
`fn207F_1AA8/1ACE/1AF4` take `DH=[BX]` (property); on this machine (`tB764==2`)
they take the VGA painters (`1C83`/`1BDF`/`1B71`). Live trap at `1AA8` entry
(`0x1BA68`): `DH=0xAC`, `BX=0x867`, `DI=0x167`.

**CORRECTED 2026-12-17 — `AC00` is a 4-plane composition page, not a 1-bpp
plane.** Live plane-select dumps (`GC[4]=0..3`) show all four planes populated
at the same offset; recombining them yields the full-colour map
(`/mnt/data/opencode/viewport-live/page3_AC00.png`). The old "planes 1–3 at
`+0x2000` read all-zero" came from reading only the selected VGA plane. The
commit `24D7` is a 4-plane latch copy using write mode 1 (`GC=0x0105`), not a
1-bpp->linear expansion. See "Verified rendering model" above. Dumping `0xAC00` 8 KB
before/after an arrow-scroll shows ~3.8 KB change; the change map
(`ac00-scroll-diff.png`) covers exactly the scrolled region — i.e. **arrows
recompose the tile grid into `AC00` (4 planes; the earlier diff read only the selected read-map plane) via the `18EF→1AA8→1C83` path**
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
viewport-culls with bounds tests (`relX -0x73..+0xA7` — `0800:0848` is `83 7E E8 8D`,
sign-extending imm8 `8Dh` to `0xFF8D`; `relY 0xF080..+0x0F98`; same-page `relX 0x0D..0x27`
and `relY 0..0x18`, cursor-relative `+0x1A/+0x0C`), then paints:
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
1/insn-stream). **Resolved 2026-12-17:** `1C83/1BDF/1B71` read the tile atlas
from `DS=0xA400` and write `ES=AC00`; all four AC00 planes are populated (live
plane-select dump), and `18EF` programs GC write mode 2 + bit mask 0
(`GC[5]=0x02`, `GC[8]=0x00`) so the `movsb` source reads load latches and the
mask-0 writes copy all four planes. The earlier "planes 1–3 homeless" claim
was an artifact of reading only the selected VGA plane. Open: exact per-tile
call count and `A400` load/expansion writer chain; composer table population
(combat/E4 staging).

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
composed strip into visible VRAM. **Closed 2026-12-17:** planes 1–3 are present at the same AC00 offset and
selected through the VGA plane registers; all four planes are copied by the
mode-2 write-mode-1 latch blit (`GC=0x0105`). Live on the world-map screen (with
`w014A=1`), AC00 cols 13..39 == A000 cols 13..39 across all four planes
**21600/21600 bytes identical**, and plane-select recombination reconstructs the
320×200 screenshot **64000/64000**. The earlier 5400/5400 comparison was made
on a screen where A000 held an overlay; it compared only the selected read plane.
`B800` remains the CGA-only path (invisible in EGA).

### Main Game Loop — canonical: [`main-loop.md`](main-loop.md)

The core loop runs while `w0152 == 0`: **Input → Key Dispatch → Timer → Economy →
Animation+Render+Border → BLD** (`fn0800_0000`; full pseudocode + per-phase live
notes in `main-loop.md`). Render gate: Phase 5 (`18EF` tile grid + `06C3` border)
runs when `w014A != 0`; Phase 6 (BLD/text) when `w014A == 0 || w01A8 != 0`.
Key facts: `w4FBA` is the constant boot adapter index (NOT a screen mode);
per-frame `06C3` takes the adapter branch (`245C` on EGA); arrows repaint tiles
via `18EF`, SPACE opens the action menu (`0800:2C50`).

### Screen Composition Pipeline (3 passes)

1. **Pass 1 — Map composition** (`fn207F_18EF`): 13 tile rows × 13 full 16×16 tiles + half-width side byte
   composed into the 4-plane `AC00` page using atlas `A400`
   (`fn207F_1AA8/1ACE/1AF4` → `1C83/1BDF/1B71`); tile property byte at
   render-seg `0x7AD[tile_index]`. Object/entity layer `0800:2A93` may paint
   through `0377`/`28EB` (all-zero on the peaceful start map).
2. **Pass 2 — Commit / border** (`fn1F3D_06C3`): adapter 2 calls
   `245C(0,AC00,0,A000,0x0D,0,0x1B,200)` to copy the 27-byte right region to
   the visible framebuffer; adapters 0/1 call `1CB8` (CGA border to B800),
   adapter 3 calls `1D3A`. Loaded images (`A800` page) are committed through
   `1F3D:0086` → `245C`.
3. **Pass 3 — Text/menu overlay** (`fn1E56_03F5` → `1F3D:00D5` →
   `2251` for adapter 2): writes glyphs directly into `A000` with GC write
   mode 2, bypassing `AC00`; colors/positions in `1E56` window tables and
   `B772/B773/B775/B776`.

### Viewport Clipping (`fn207F_24D7`)

Core framebuffer blitter with 4 cases by `tB764` (render-seg 0x1DE9 config).
No standalone viewport-dimension-config function exists (`fn207F_1B80` does
**not** exist — earlier references were wrong). Verified 2026-12-17:

| `tB764` | Mode | Limit | Target | Stride | Details |
|---------|------|-------|--------|--------|---------|
| `0x00` | CGA 2-bpp | 0x50 (80) | `0xB800` | 0x28 | row/parity split at 0x2000; CGA path |
| `0x01` | Tandy/4-plane | 0xA0 (160) | `0xA000`/plane path | 0x2000 plane step | `rep movsw`; 4-row mod engine |
| `0x02` | **EGA/VGA 320×200×16** | 0x28 (40) × 0xC8 (200) | `AC00`→`A000` | 0x28 | `GC[5]=0x01` = write mode 1 (latch copy), `rep movsb`; live-verified |
| else (`0x03`) | 320-byte linear | 0x140 (320) × 0xC8 | `0xA000` | 0x140 | `rep movsw`; 320×200 8-bit path; not proven "mode X" |

**`fn207F_275C` — 8×8 cell/pattern stamper (decoded 2026-12-17).** Signature
`275C(srcOff, srcSeg, cellX, cellY)`; source is 32 bytes (8 rows ×4 bytes) in a
mode-specific per-adapter tile format. It is used for window-frame 9-patch
cells (`1E56:0004`, calls at four edge/corner positions) and stats overlay
stamps (`0800:4334`). Sub-modes:
- **mode 0 (CGA)**: `ES=B800`, `DI=cellY*0x140 + cellX*2`, 4 iterations; each
  writes 2 words at the even bank then 2 words at `+0x2000` (odd bank) and
  advances +80 = 4 row pairs/8 rows → 8×8 glyph in 2-bpp CGA bank layout.
- **mode 2 (EGA/VGA 4-plane)**: `ES=A000`, `DI=cellX + cellY*0x140` (character
  row = 8 scanlines ×40 B); GC[5]=0 (write mode 0), GC[8]=0xFF, GC[1]=0;
  8 rows, per row selects sequencer map mask planes 1/2/4/8 (`0x0102/0x0202/
  0x0402/0x0802` on `3C4h`), copies one source byte per plane into that plane
  at the same offset (with `dec di` after each `movsb` so all four planes share
  the byte column), then `add di,0x27` (+1 from movsb +39 = 40 B/row).
- **mode 3 (MCGA mode 13h)**: `ES=A000`, `DI=cellY*0xA00 + cellX*8`; 8 rows,
  each row reads 4 nibble-packed source bytes and expands each via
  `and 0x0FF0` → two output bytes `[L&0xF0,L&0x0F]` (8 pixels), then advances
  to next scanline (+0x138 after 8 bytes = 320 B stride).
- **default/mode 1 (Tandy/other)**: `ES=B800`, `DI=cellY*0x140 + cellX*4`,
  two passes of four words with `+0x1FFC` bank stepping, row net +0x50.
`275C` is therefore the adapter-specific 8×8 cell blitter behind window
borders/panels and stats cells, distinct from the 16×16 map-tile painters and
the 8×8 text-glyph writer `2251`.

**`fn207F_245C` (blitter-context wrapper)** stores the 8 args into
`B78A..B79C` (srcOff, srcSeg, dstOff, dstSeg, srcX, srcY, width, height) with
mode-dependent scaling (`tB764`: mode2 ×1, mode0 ×2, mode1 ×4, mode3 ×8) and
calls `24D7`.

### Location graphics / room helpers (segment 135D)

**Correction 2026-12-17:** there is **no** `DISP`/`LOAD`/`INIT`/`CLEAR` dispatch table at
`fn135D_0004+0/+0x10/+0x20/+0x30`; the segment contains ordinary functions
(`0004`, `01E9`, `0288`, `02A8`, `02D2`, `0327`, `03AA`, `04AB`, `055A`, `079C`, `0913`,
`0980`, `0AB6`). **`fn135D_0004` is not the general building-entry image/helper (corrected
2026-12-27e):** its sole caller `0FDC:018C..01B7` runs it only after the outer epilogue when
BLD argument `[bp+6] == 0x14` (ENTRANCE.BLD) **and** `D342 != 0`. It reveals the Star League
cache room: copies story `0..3` byte0 to saved `3248+` and clears story byte0 to FF, zeros
`C620[0..7]`, sets cursor `A44B/A44D = 0x0C06/0x0C7E`, calls `207F:00D1(0x1B0, 0x2FE8)`,
`0800:28CC(2)`, fills `1DE9:564..7A3` with `D0`, calls `0800:2DA8(4,0x0E)`, clears
`1DE9:9F3..9F5` to FF, sets `w4FBC=1`, loads/decodes `STARLEAG.ICN` (DS:0x2068) through
`1F3D:063B`/`049D` and `207F:0260` into `A400`, sets `w3988=2`, then runs
`1DA8`/`1314`/`18EF`/`1F3D:06C3`, waits `0x3C` retraces, calls
`135D:0AB6(0x0C03,0x097D,0xFFFF)`, sets `C620[0..7]=8`, recursively runs
`0FDC:0008(0x17)` (INSTRUCT.BLD) and then loops `135D:0AB6(i,0,0)` for each nonzero
`D34F[i]` (`i < 0x0B`). `0AB6`/the D118/3248 tail remain partially OPEN. `0800:32B3`
(load path) also calls `135D:0004` for this endgame reveal, not for ordinary shops.

### Building entry — scene clip, prompt and BLD window text

1. `fn0FDC_0008` receives the resolved BLD index (`[bp+6]`; inputs `<0x12`/`<0x16` map through
   `DS:0x4602` slot remap), calls `1D30` to load/decrypt the BLD file.
2. **Entry scene clip (`0FDC:008E..00AC`):** `bx = bld_index`; if `DS:0x141A[bx] != 0`, calls
   `0800:48B7(scene_index, 1)` before the script. The 26-byte table (file `0x3B5CA`, fixture
   `DS_141A_bld_scene_anm`) is indexed in `world_bld_name` order:
   `0,17,0,21,21,18,0,0,18,0,20,19,0,0,0,21,0,0,0,0,0,0,0,0,0,0`.
   Thus CITADEL→O17, REPAIR/GARAGE→O18, PARTY→O19, ARENA→O20,
   WEAPON/ARMOR/WEAPON2→O21 (all single-frame scene clips; training and most shops = 0 no
   call/draw). `0800:48B7` builds `"O<decimal>.ANM"`, always consumes one raw `207F:0BC0`
   draw, applies the `0800:4900..494D` gate with `DS:0xAC4[D35B]` masks
   (`3/0xF/0x3F`), forces play for index `>7` (all table values 17..21), plays frame 0
   (and only frame while header delay byte nonzero), waits 50 retraces (none for index 8)
   and leaves the final frame at window 4 **(8,8)** over the retained world panel.
   Scene clip waits are HARNESS-collapsed to the final frame in C; decoded pixels and the
   one RNG draw are exact.
3. `0FDC:01C0` bytecode interpreter runs; in the Citadel it selects/clears window 6
   `(14,1,25x23; pixels 112,8..312,192)` and prints the action menu/text there. There is
   **no 135D tile-map interior for ordinary buildings**; the left panel keeps the world
   panel with the scene clip pasted into window 4.
4. **World prompt (`0800:1C12:1E02`):** before `0FDC:0008`, the trigger path calls
   `1CD3:17C6` (select window **7** `(14,10,25x5)`, clear, draw 9-patch frame **0**),
   prints `DS:0x430 "Will you enter the\r"` + building name + `DS:0x444 "?"`, then
   `0800:1A13(1)` Yes/No. The prompt therefore touches only the right-side window-7 box
   (x112..311,y80..120 + frame3 border margin); it never clears the world panel/map. On
   Yes `0FDC:0008` loads the BLD and may overwrite the right side via window-6 clear; on No
   the next main-loop world repaint overwrites window 7 in the map region.
5. **Outer epilogue (`0FDC:015D..0172`):** after terminal `FF`, selects window 4 and clears
   it (`1E56:0388`, erasing the entry scene clip), selects window 3, runs `0800:4CAC(1)` to
   restore the BLD status panel; only then, for arg 0x14/D342, runs `135D:0004`.

### World-map render

1. `fn1431_0091()` renders map tiles into the right panel
2. Scroll/viewport ops compensate `-0x50` to align pixel X=80 with tile offset 0
3. `fn207F_1DF8()` derives cursor tile from `tA44B`/`tA44D`: `tileX = (tA44B >> 1 & 0x07) + 2`, `tileY = (tA44D >> 1 & 0x07) + 2`, `index = tileX + tileY * 24`
4. 3 tiles beneath the cursor rendered per frame via the arrow-key handler

### Image Rendering Pipeline

**1. Nibble-packed staging (`1DE9:244B`, 32000 B)**: each byte = 2 pixels (4-bit
index 0–15).
**2. EGA planar pages (VRAM)**: 4 planes share each aperture offset; each page
is 40 B/row × 200 rows = `0x2000` per plane (8 KB). Pages: `A000` visible,
`A400` 16×16 tile atlas, `A800` staged image, `AC00` map composition. Read
plane via GC[4] (Read Map Select), write via sequencer map mask / write modes.
**3. Conversion**: `207F:0260` expands nibble-packed `0x1F40` bytes into a
4-plane page (`A800`) using GC write mode 2 + bit-mask/set-reset; `207F:0A9F`
writes a planar tile/row into `A400`; `245C`/`24D7` copy 4-plane rects
between VRAM pages (write mode 1 latch copy for adapter 2).

**Asset pipeline**: `CMP/ICN` (2-byte LE size + 1-byte format) → RLE decompress
(`22F8` row-major / `2368` column-major) → nibble-packed staging `244B` →
`0260` → `A800` → `0086` → `245C` → `24D7` → visible `A000`.

### Known gaps (rendering)

- **`w4FBC` exact gameplay effect CLOSED (2026-12-17):** exhaustive grep finds only two
  reads, both inside `fn1F3D_049D` *after* `cmp [4FBA],0 / jnz 0521`. Therefore `w4FBC`
  can only affect the CGA/64K-EGA path: `w4FBA==0` selects `0163` decode width `0x04`
  (vs `0x50`) and runs optional `01D7` 4-px strip decode. On `w4FBA=1/2/3` the entire
  tail is skipped, so all gameplay writes to `w4FBC` are inert (explains live EGA
  `w4FBC=1` with 104-px panel). It is not a viewport/layout switch.
- **Descriptor table `[539E]+39FA` contents CLOSED (2026-12-17):** `1F3D:070A` is the only
  writer (grep `39FAh/39FCh`: one writer function, reads in `0800:051B`, `0800:0E4B`,
  `0800:2A93`, `1631:1F73`). Boot `0D27` loads `BTBORDER.CMP` (`ds:0CAE`→`0AE5` ptr
  `[540E:4066]`), `TINYLAND.CMP` (`ds:0CBB`→`[5410:4588]`), then `MECHSHAP.CMP`
  (`ds:0CC8`→`049D`→`246C:244B`) and calls `070A` 27 times to extract **IDs
  0x00–0x177 (376 sprites)** from the decoded MECHSHAP staging image into heap descriptors:
  ranges 0x00–0x0B (24-row×3-col), 0x0C–0x0F, 0x10–0x23 (8×1), 0x24–0x77, 0x78–0x7B,
  0x7C–0x7F (14×2 / 8×1), 0x80–0x81 (16×2), 0x82–0x91 (8×1), 0x92–0x9D (24×3),
  0x9E–0xA1, 0xA2–0xA5, 0xA6–0xB9 (8×1), 0xBA–0x10D, 0x10E–0x121, 0x122–0x175,
  0x176–0x177 (11×2) — contiguous, no runtime rewrite. `070A(id, x, y, cols, rows)`:
  alloc `cols*rows*4+4`, header `[ptr+1]=rows-1`, `[ptr+2]=cols`; stores far pointer at
  `[56FC]+39FA+id*4`; copies from staging `246C:244B` via `0931` (adapter-scaled x/y).
  So descriptor contents are boot-static per ID (no per-scene repopulation).
- `tB764 == 0x03`/MCGA mode-13h path **verified**: non-VGA `18EF` staging in render-seg `244B` (160 B/row 4-bpp) → `06C3`→`1D3A` expands to A000 at x=104..319 (see verified model above). `275C` is fully decoded (2026-12-17): adapter-specific 8×8 cell/pattern stamper for all four modes (`0xA00` y-stride on mode 3), see "fn207F_275C" above.
- `w3988` **resolved**: tile/location graphics load state (0x2A0F:3988 live 0; nonzero suppresses `0800:240B` animation page swap; 1/2/3 load phases).
- `w37FE` **resolved**: primary text colour word (0x2A0F:37FE live 0x0F; companion `0x377E`; passed to `00D5`→`2127` as B772/B775) — not a text-mode flag.
- **64-entry object/marker layer** partially resolved (see "Additional verified state" below): table `0x2A0F:D457/D497/D4D7/D517`, `183B:27C9` writer, `2A93→0377/28EB` painter; open: complete call-site/arg semantics and tile table `[539E]+39FA` contents by scene.
- Combat screen layout: stats/status U1 closed 2026-12-17 (View A/B above); combat left-panel/menu/feedback layout partially closed (see `docs/combat-system.md` §20/§22; `183B:14C3`, `1774`, `2B87`, `193B`, `2591`, `1465/0FAE` message gates). Remaining: a few live-only message placements (`32C6` closed 2026-12-17 as the 24-slot ×0x30 order queue / movement-mode byte0, not terrain).

### Additional verified state (2026-12-17 live/static pass 2)

- **`w37FE` = text colour word, not a text-mode flag.** Live `0x2A0F:37FE = 0x000F`
  (game state; companion `0x2A0F:377E = 0x0000`). `1E56:03F5` passes the window's
  `[37FE]` and `[377E]` words as the last two colour args to `1F3D:00D5`, which
  passes them to `207F:2127` (sets `B772`/`B775`, text plane masks `B773`/`B776`);
  `0800:00C1`/`0800:2867` set `37FE=0x0F` before printing normal text; values
  `0x0E` (highlight), `0x0A`, `0x08`, `0x02`, `0x01` appear at call sites. The two
  old memory-map labels ("text mode flag", "encounter active count") were wrong.
- **`w3988` = tile/location graphics load state (animation-swap guard).** Live
  `0x2A0F:3988 = 0` on the world map. `0800:240B` returns immediately when
  `w3988 != 0`; when 0 it cycles `w5800` 0→1→2, reads page
  `3092:D582 + (w5800<<7)` and updates 10 entries from table `DS:0x4B0`
  (adapter 2: `0A9F` writes tile data into `A400`; other adapters: `28A8` copies
  into `3092` staging). Writes: `135D:013D` sets 2 after `0260` expands the
  location graphic/tile page into `A400`; `135D:06DE` sets 3 while loading BLD
  room data; `0800:2E9D` sets 1 during tile-page setup; `051B` tests 1/2 for
  transition repaint paths; `0800:4621`/init clear 0/0xFFFF.
- **`A400`/`A800` repopulation writers.** `A400` is filled by `0260` from decoded
  `3092:4614`: `0800:2E89` (tile page) and `135D:0129`/`135D:06A6` (building
  location graphics); animated tile slots are refreshed via `0800:240B`→`0A9F`.
  `A800` is filled by `0260` from decoded images in title (`0D27`), stats/detail
  (`0DAB`, `1467`) and room setup (`1CD3`), then shown via `0086`→`245C`→`24D7`.
- **Second `0163` caller = `0800:1AFD`** (CGA ANM-frame decode → `246C:336B`,
  DL=0x16, CX=0x790; source from `23EC` decoded frame; called from `0800:48B7`
  and `11B8:16B2`), not map-entry border assembly.
- **64-entry map object/marker layer (`0800:2A93`).** Verified 2026-12-17
  (static + live): table in game state `0x2A0F`:
  - `D457[64]` marker/tile id;
  - `D4D7[64]` = X low 7 bits (`wordA & 0x7F`), `D517[64]` = Y low 7 bits
    (`wordB & 0x7F`);
  - `D497[64]` = high byte of `wordA | wordB`, interpreted by 2A93 as low nibble =
    X bits 8–11, high nibble = Y bits 12–15 (thus X/Y high/flag bits);
  - `D557` = word slot counter, incremented after reads; only the low byte is
    compared to 0x3F and wrapped to 0 (`AH=0`).
  `183B:27C9(id, wordA, wordB)` appends at `D557`, writing D517 at the old
  index; call sites verified: `183B:0989` (0x7E), `183B:0B11` (0x80/0x81 by
  D55E<1), `183B:0BCA` (0x7E), `183B:0C01` (0x7E), `1631:1A50` (0x7E),
  `1AE8:0B18` (0x7F), `1AE8:1B7F` (0x7E), `1AE8:1C6E` (0x80/0x81 by D55E<1,
  dynamic id — **not 1AE8:3268**), `1AE8:1EA7` (0x7C). Contexts are removal/
  death/hit markers (0x7E/0x80/0x81 at unit positions immediately before
  slot invalidation; 0x7C offset from unit by (−1,0)/(0,−1)). `183B:27C9`
  itself performs no validity/status writes. **M3.3b correction:** 2A93 toggles bit 0 only
  for `(id&0x7E)==0x7C` — i.e. only 0x7C↔0x7D; 0x7E/0x7F are not matched by the mask and
  do not toggle. The doc mapping Fire/Impact/Wreck is inferred.
  `1CD3` case 0x03 and case 0x23 clear entries with `(D457&0x7E)==0x7C`
  (case 0x23 additionally requires D497==0x8A); new-game `0800:4F8F` clears
  D497/D4D7/D517 and D557=0 but **not D457** (quirk: ids remain).
  `2A93` computes `relX = X − A44B + 0x1A`, `relY = Y − A44D + 0x0C`, applies
  signed window tests (`relX` in **-0x73..+0xA7** — `0800:2BC5` is `83 7E FA 8D`,
  sign-extending imm8 `8Dh` to `0xFF8D`; `relY` in 0xF080..0x0F98) and same-page
  off-screen tests when high nibbles match cursor high byte; then masks X/Y
  to 0x7F and paints via descriptor `[0x539E]+0x39FA + id*4` (offset word +
  segment word; reader selector live 0x2A0F; writer `1F3D:070A` stores to
  `[0x56FC]+0x39FA` and allocates the sprite via `1F3D:05BC`→heap INT21 48h).
  Adapter 2 → `0377(dst 0:AC00, src descriptor, x<<3, y<<3)`; others →
  `28EB(..., dst 246C:244B)`. `0377` header parse: skip byte0, `lodsw` at +1
  gives `rows-1` low and `columns` high; data at +4; live ids 0x7C/0x7D
  → `4859:2FB8/302E` header `00 0D 02 00` = 14 rows ×2 byte-columns (16 px),
  0x7E/0x7F → `4859:30A4/30CA` `00 07 01 00` = 8 rows ×1 column (8 px).
  `0800:051B` before 2A93 checks `[538A]:D346==0`, then after 2A93 clears
  `406A[0..0xB]`, paints 8 party + 8 enemy + 4 mech descriptors from unit-story
  tables via 0377/28EB, repositions 8 units (`191B`, 400C/403E, 4072=1), loads
  4 mech positions from `D724`, optional 4 fade descriptors from `0xD13` when
  `[398E]≠0`, and restores cursor. Live peaceful map has all 64 entries zero
  (descriptor table populated regardless).

### Window/menu UI engine (`1E56`, live-verified 2026-12-17)

**Descriptor table.** `[56DE]` is a segment selector; live `[56DE] = 0x29D8` (same as
`[53E4]`/`[53E6]`). Window records are 16 bytes at `id<<4`; `1E56:0281(id)` copies them to
the live window variables, first saving current fg/bg/cursorX/cursorY back into the
previous descriptor when `[4FA2]!=0`:

| Rec off | Live var | Meaning |
|---|---|---|
| +0 | `[56D0]:39A0` | left X (char col) |
| +2 | `[56D2]:39A4` | top Y (char row) |
| +4 | `[56D6]:3990` | width in chars |
| +6 | `[56D8]:393A` | height in rows |
| +8 | `[56DC]:37FE` | foreground colour |
| +0A | `[56E0]:377E` | background colour |
| +0C | `[56E2]:3748` | text cursor X |
| +0E | `[56E4]:374E` | text cursor Y |

**Static descriptor table source (verified 2026-12-18):** runtime linear
`0x29D80` (segment selector `[56DE]=0x29D8`; static word `0x285B` + relocation `0x17D`)
= EXE **file offset `0x2B9B0`**, length `0x368` (fixture anchor
`TABLE_WINDOW_DESCRIPTORS`). Layout: window records `id*16` for ids 0..8 (0x00..0x8F),
menu records at `0x90 + id*16` (up to 0x31F), three 12-word shape arrays at
`0x320..0x367`. Static window rows (`x,y,w×h,fg/bg,cursorX,cursorY`):
id0 `0,0,40×25,0F/0,0,0`; id1 `14,15,25×9,0F/0,0,0`; id2 `1,1,38×23,0F/0,0,0`;
id3 `1,13,11×11,0F/0,0,0`; id4 `1,1,11×11,0F/0,0,0`; id5 `10,1,29×16,0F/0,0,0`;
id6 `14,1,25×23,0F/0,0,0`; id7 `14,10,25×5,0F/0,0,0`; id8 `0,0,16×25,0F/0,0,0`.
Static menu1 @0x90+0x10: `+2=0 (Yoff), +4=0x19 (highlight width), +6=8 (rows), +8=0
(sel), +0xA=0x0F, +0xC=0x0E (highlight colour)`. The runtime/live snapshot
`/mnt/data/opencode/ui-window/live_descriptors.bin` has mutations/scratch and must
not be used as embedded defaults: live id1 became `14,13,25×7` cursor `(17,7)`, live
id3 cursor `(10,10)`, live id6 cursor `(6,18)`, live SPACE-menu id1 row count 7
(party gate 8) and extra scratch at 0x380/0x3D0. BARRACKS selects `FE 06` = static
id6 `(14,1,25×23)`; id2 is not the default.

- **`1E56:0004(id)` — 9-patch frame (implemented in C 2026-12-18)**: id indexes five
  far pointers at `DS:0x4FA4` (file `0x3F154`, segment `0x285B`→0x29D8): ids 0/1/2→shape
  `0x350`, id3→`0x338`, id4→`0x320`; each 12 words with **`0x00FF` sentinel**. Shapes:
  0/1/2 `0,1,6,7, 4,FF, 5,FF, 5,FF, 4,FF`; 3 `2,3,6,7,4,FF,5,FF,5,FF,4,FF`; 4
  `0,1,2,3,4,FF,5,FF,5,FF,4,FF`. Corners at `(leftX−1,topY−1)`,
  `(leftX+width,topY−1)`, `(leftX−1,topY+height)`, `(leftX+width,topY+height)` via
  `207F:275C` (adapter-2 planar overwrite); edges via `1E56:01E7` top/bottom dir1 width and
  left/right dir0 height, skipping/stamping cell 4 (top/bottom) or 5 (left/right) and
  returning indices 6/8/10/12. Cell page: `BTBORDER.CMP` (287 B, format byte 0x01, sha256
  `a4095d7e…`) decoded with `207F:22F8` signed-repeat row-major RLE (32000 B, FNV
  `0x06efbe26`, only top-left 64×8 px = 8 cells non-zero), adapter-2 `0260` nibble→plane
  expansion, boot `0D27:0278` `1E56:0AE5(246C:244B,0,0,8)`→`0A3B`→`207F:0313` capture:
  8 cells × 8 rows × 4 plane bytes = 256 B (FNV `0x014f3f93`, sha `76687e2c…`). C embeds
  this page in `font.c` (`text_frame_cells`) and `text_frame_draw` writes chunky EGA colour
  indices into `g_fb` (clipped to 40×25; adapter 0/1/3 cell formats not modelled).
  BLD `FA id` calls this immediately at the FRAME event.
- **`1E56:01E7(shapeOff,shapeSeg,startIdx,x,y,count,dir)`** — shape-run stamper: stamps
  `count` cells advancing x if dir≠0 else y, cycling shape array and skipping `0x00FF`;
  returns next index. (Not a list/text renderer.)
- **BLD opcode mapping (verified 2026-12-18):** `FE id` → `0281(id)` window select;
  `FD` → `0388` clear; `FA id` → `0004(id)` frame; `F0 x y` → text cursor X/Y
  (`2A0F:3748/374E`, not margins); `FC` → inline `03F5(str)` + `strlen+1` advance; `F9` →
  `0B5E(menu)` menu/highlight; `F2`/`FB` wait/delay; `F5` synchronous `1CD3:0004` dispatch.
  `F9`/`0B5E` uses menu record `+0xC` colour (menu1 `0x0E`). C implements the
  static descriptor table bytes (file `0x2B9B0`, len `0x368`) in `font.c` and a
  `loop.c` event bridge for select/clear/cursor/inline-03F5; frame pixels remain open.
  C interactive input (`198262e`) implements `0B5E` menu highlight/keys and
  `0800:1A13` Yes/No with staged keys via `loop_bld_*` APIs (default legacy auto mode off).
- **`1E56:0388`** — window clear/fill with background `[56E0]:377E` via `1F3D:01FB` from
  `(leftX*8,topY*8)` to `((leftX+width)*8−1,(topY+height)*8−1)`, then zeroes text cursor
  `[56E2]:3748` and `[56E4]:374E`.
- **`1E56:03F5(strOff,strSeg)`** — control-code text interpreter: byte0x0D newline/flush,
  0x02 flush then **next byte→bg**, 0x06 flush then **next byte→fg**, 0x09 flush then next
  byte→cursor X (wrap to 0/re-read if ≥width), 0x13 pad to column operand, 0x20 word wrap,
  0x00 end, bit7 = mask byte to 7 bits and set stop-after-this-char flag (not inversion),
  other chars append/wrap; buffers `[bp-5E]`/`[bp-32]`.
- **`1E56:07CB(str,seg,linefeed)`** — flush line: pads with spaces to window width, draws
  via `1F3D:00D5(leftX+curX,topY+curY,fg,bg)`, advances or line-feeds; if `curY≥height`
  scrolls the window up one 8-px text row with `207F:245C` (A000→A000 adapter 2,
  A000 0xA00→A000 adapter 3, B800→B800 adapters 0/1), clears bottom row via `01FB`, then
  draws at bottom.
- **`1E56:0AE5(srcOff,srcSeg,x,y,count)`** — allocates `count*32` bytes via
  `1F3D:05BC` heap and copies `count` 8×8 cells via `1E56:0A3B` (advancing x, wrap 40→y++);
  returns far pointer in DX:AX. `0A3B` cell copy: adapter 2 uses `207F:0313` (8 rows ×4
  plane bytes); others use word copies with strides 0x28/0x50 and source offsets
  `0x140*y+2*x` / `0x500*y+4*x` (adapter-3 formula inferred, untested).
- **`1E56:0B5E(menuId)`** — highlight-bar menu: loads menu record, wraps selection, draws
  bar via `207F:2B87(x=leftX, y=windowTop+recordYoff+sel, width=record+4, colour=record+0xC)`;
  reads keys `1F3D:0259`→`0D1D`; Up `0xFFB8`/Down `0xFFB0` move/wrap; Enter/Space confirm;
  ESC ignored (unreachable restore); returns selection. Strings/rows are printed by the
  caller with `03F5` before calling 0B5E.
- **`1E56:0D1D(key)`** — navigation normalizer: `W/w/8` Up, `X/x/2/backtick` Down,
  `A/a/4` Left, `D/d/6/0x0C` Right, `Q/q/7/\` Home, `Z/z/1` End, `E/e/9` PgUp,
  `C/c/3` PgDn; existing negative arrow codes pass through; other keys (incl. S/P) unchanged.
- **`1543:0CDE`** (file `0x1150E`; verified 2026-12-19 audit) — numeric line editor on
  `[5574]:0x12`, **no prompt of its own** (caller prints prompt/account). Resets buffer to
  `"0"` on entry; window fg `[5552]:37FE = 2` (1 when `[5554]:4FBA==0` / CGA), restored 0x0F
  on exit; loop saves text cursor, prints buffer via 03F5, erases window band with
  `1F3D:01FB` (x1=(39A0+3748)<<3, y1=(39A4+374E)<<3, x2=(39A0+3990)<<3−1, y2=y1+7, colour 0;
  geometry pointers apart from 3748/374E/39A0 are runtime; M4.2a `2a8b323` records geometry
  (`x1=(39A0+3748)<<3`, `y1=(39A4+374E)<<3`, `x2=((39A0+3990)<<3)-1`, `y2=y1+7`, colour 0)
  and prints buffer each pass; source-table identities 39A0/39A4/3990 remain inferred, live-window geometry mapping + host rendering now implemented in blocking stock mode 2026-12-27j: `loop.c` uses live `left_x/top_y/width` + saved cursor, `text_03f5_len` per pass and `text_fill_rect_1fb` for the 1F3D:01FB band), waits
  raw `0259`. Keys: Enter accept; digit `'0'..'9'` only if strlen<7, leading zeros collapse
  by left-shift before append, else ignored; ESC resets buffer to `"0"`; Backspace truncates
  (len≠0); all other keys ignored (negative extended codes not handled). Returns 32-bit value
  in DX:AX via truncated multiply-add `v = v*10 + digit` (`207F:3E2E`), max 7 digits
  9,999,999. `207F:2FDC` is stack probe, not UI. C implementation landed `cb0b264`:
  `bld_number_edit` internal fallback uses `BldLink`/staged keys, emits `BLD_EV_WINDOW_FG`
  2 (adapter0 1) -> 0x0F, dry/no source returns 0 without blocking; `BldNumberCb` stays
  host override; M4.2a `2a8b323` adds per-pass buffer print + `1F3D:01FB` erase geometry.
  Blocking ComStar stock path (`bld_stock_number_key` + `LOOP_BLD_PAUSE_STOCK_NUMBER`,
  group 76) and REPAIR ammo purchase (`bld_ammo_number_key` + `LOOP_BLD_PAUSE_AMMO_NUMBER`,
  group 77) implement the full key loop, render and erase; SDL maps Backspace/Escape/numpad.

**SPACE-menu row resolution:** fresh/no-party = 7 rows (Return, Change, Inspect, Heal, Load,
Save, Show); if any story slot 0–3 is non-`FF`, `0800:2C50` increments menu-1 row count
7→8, window top 0x0D→0x0C and height 7→8 and prints Allocate chunk `0x0543` too, yielding
**8 rows with both Allocate and Load** (suspend/live proof in
`docs/engine/input-navigation.md` §SPACE menu).

### Combat UI / message pipeline (verified 2026-12-17)

- **Menu/panel windows:** `183B:14C3` uses window **4** for the unit portrait/header
  (`0DAB:18E8`) and window **3** for the command menu; `183B:24F0` (messages setting
  `DS:3D3A`) and `183B:2556` (combat graphics yes/no `DS:3D5E`) also use window 3 and
  store results at `[55F4]:2E38` / `[55F6]:2E3A` (`2E38` gates message output through
  `0FAE:1DAB`; `2E38==2` is a special case not yet separately decoded). `183B:2591`
  selects window 3, submenu `DS:3D73` (`Scan.../Friends/Enemies/Cancel`), and on selection 1
  calls `0DAB:1467(slot, sel*0x0C, flag)` (the same View-B detail browser; guards:
  `C79B==2` sensors-destroyed string `3DCD`, no live extended slots `0x10..0x18` string
  `3E19`, human-only note `3D94`). `183B:000A` makes **no** palette call; `1F3D:0525`
  palette loading is inherited from earlier screens.
- **Window descriptors live values:** `[56DE]=0x29D8` live; window records 16 bytes
  (`x,y,w,h,fg,bg,cursorX,cursorY`), menu records at `[56DE]:0x90+id*16`
  (`Yoff,width,rows,sel,colour`). The exact bytes are in the window-engine section above
  (live table artifact `live_descriptors.bin`); the portal corpus lacks the boot-initialized
  table, so use the live dump.
- **`183B:1774(slot, mode)`** — unit/turn panel + route update:
  - `mode != 0` prefix recomposes the camera: `0800:17BB(x,y)` → `207F:1314(cursorX,cursorY)`
    → `207F:18EF` → `0800:0E4B`, then `1F3D:06C3`.
  - Width class: wide slots **0–3 and 12–15** use `width=3`, `bp-2=-1`, `bp-4=-2` →
    three calls `2B87(x=0x19=25, y=0x0A..0x0C+i, w=3, colour=0x0F)`; all other slots use
    `width=1`, `bp-2=bp-4=0` → one call `2B87(26, 12, 1, 0x0F)`. Each call also sets
    `[560E]:0B782=1` (read only by `2B87`'s MCGA mode-3 branch; a no-op on EGA/VGA). `2B87` is the cell-coordinate block-fill/invert primitive: EGA path sets
    GC5=2 (write mode 2), GC8=0xFF, GC3=0x18 and writes `width` bytes × 8 scanlines at
    `y*0x140 + x` (40-byte row advance); mode 3 duplicates the nibble when `B782` is set.
  - After the blocks, slots `>= 0x0C` **return early**. Slots `< 0x0C` then call
    `183B:22BC(slot, orderModeByte)` (movement budget from story `C755`/`C756`; mode 0=Walk, 1=Run (+50%+odd bonus), 2=Jump uses `C756`; actuator bits
    `C748/C749`, heat `[55EA]:slot+0x6E/5`; `mode==1` adds 50% + odd-bit bonus; `mode==2`
    alternative base) or `183B:2474(slot)` (non-mech jump/step budget: base 6, `(3*C616)>>2`
    min 3, halve if `C621>1`, cap 8), then `183B:193B(slot)`.
  - Path text loop: starts x=`0x1A` (26), y=`0x0C` (12); reads `(dx,dy)` pairs from
    `[55D8]:slot*0x18+0x40B4`; adds to x/y; glyph from table `3B06[(dy+1)*4+(dx+1)]`;
    draws one char via `1F3D:00D5` (fg 0x0F, bg 0); stops when next dx byte is `0x02`
    (empty sentinel) or 24 bytes consumed; stores final x/y at `[5610]:3778/[5612]:377A`.
- **`183B:193B(slot)`** — compute path advances: clears the slot's 24-byte row at
  `[55D8]:slot*0x18+0x40B4` to `0x02`; saves cursor `A44B/A44D` to `[5614]:E486/[5616]:E488`;
  walks the slot's `0x30`-byte record at `[55DC]:slot*0x30+0x32C6` as 4-byte cells
  (`{mode/type, packed x/y}`; `0xFF` skips); calls `207F:0971` for LoS/visibility and
  `1631:0006` for each step; writes advances `[561C]:458E/[561E]:4590` as pairs into the row;
  decrements `[561A]:3770` per cell; stores the remaining cursor index in `[55E4]:3920`.
- **`183B:28DB`** — setup scan/path trace described in `combat-system.md` §20.2 (not an
  encounter-position generator); returns nonzero iff an active extended slot `12–23` exists.
- **Messages/presentation:** `0FAE:1DAB(ptr)` checks `DS:[2E38]!=0` then `1E56:03F5(ptr)`
  (the windowed control-text formatter). `0FAE:03AB` clears the `0x30`-byte order row at
  `32C6`, computes budget (`22BC`/`2474`), scans nearest target (`0BB5` distance
  `(max(|dx|,|dy|)>>1)+min(|dx|,|dy|)`, strict `<`), `0F24` range band 0 short/1 medium/2 long/3 out,
  writes direction/packed cursor coords to `32C6..C9`, calls `193B`, optionally `1774(slot,1)`;
  `0FAE:16AB` is the movement-step occupancy/adjacency blocker (returns 1 blocked; flag1 may kill
  blockers), not a target selector; `0FAE:1057` prints message in window 4 + waits key `0259`; `0FAE:1FDF`
  prints window 3 message; `0FAE:1EA2` facing lookup; `0FAE:1F09` centers camera;
  `0FAE:1F73` sprite blit (`28EB` for non-adapter-2, `0377` for adapter 2).
- **Post-fire presentation (`1AE8:12C7`/`1E46`):** `12C7` draws unit→target line via
  `1EA2`/`1F09`/`1F73`/`06C3`, animates projectile via `1F73`, prints kill/prompt messages
  through `1DAB`; `1E46` nudges cursor toward unit when 2D6 roll not 5..9 and queues marker
  `27C9(x,y,0x7C)`.
- **Equipment/item picker (`1543:0004`/`07CB`):** `0004` lists 12 inventory props from
  story `[C724+slot*0x7D+0x33+i]` using windows 4/5/3 and weapon-name table `3092:2EC7`
  (stride 0x11); `07CB(slot, 0x20, 0x0B)` shows damaged-actuator/window-4 menu, with
  `1F3D:01FB` boxes at `(8,0x48,0x57,0x57,0)` and (idx>0x0F) `(8,0x50,0x57,0x57,0)`,
  text `00D5(x=1,y=0x0A,fg=0F)`, menu `0B5E(3)`.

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
| Mode | View A sets `[014C]=1` (own modal/draw loop) and clears 0 at exit; `w014A` is not written by these views (main-loop world-render gate; see `main-loop.md`). View B is a menu/own-loop browser via `1E56:0B5E` | `0800:3D40` / `0DAB:1467` |
| Background | `BTSTATS.CMP` 320×200, loaded + drawn by the **detail view only** (load sites below) | `formats/file-formats.md` (BTSTATS listed) |
| Data | View A: 24×40 8×8 map-cell stamp grid + 3×3 map-cell block per strip; exit-path 3×3 unit refresh via `fn0800_2DA8`; View B: detail field table below | this section |
| Palette / timer | View B every 16 loop passes loads palette table `ds:0x1348` (or `0x1358` on `w4FBA==3`) via `1F3D:0525` and updates `0x134C`/`0x1360` from `0x1378`/`0x137C`; waits 1 tick via `1F3D:0006` per pass | `fn0DAB_1AFE` tail |
| Input | View A: `1F3D:0259`→`1E56:0D1D`; **SPACE (0x20) exits**; arrows move saved cursor with clamped deltas (`B8/B7/B9` Y−0x2000 if Y≥0x2000; `B0/AF/B1` Y+0x2000 if Y<0xE000; `B5/B9/B1` X−0x200 if X≥0x300; `B3/B7/AF` X+0x200 if X<0xD00). View B: `1467` pages slots via menu `0B5E`; `1AFE` waits any key `1F3D:0259`; exit clears `[014C]=0`, redraws 3×3 cells+`1314/18EF/051B/06C3` | `0800:3D40`, `0DAB:1467/1AFE` |
| Rebuild | `BattleTechCHI/Scripts/UI/StatsScreen.cs` (full-screen `Control`) | `../archive/godot-track/progress.md` |

> **Coverage (U1 closed 2026-12-17):** the remaining layout/data-table audit completed:
> exact View A/B geometry, fields, colours, draw order and load chain below; only external
> data-table bytes (0A38/0A46/0A54/0A62, 0x170 descriptors, 131C/1332, 1306, fog bitmask
> semantics) remain open. What is decoded:
>
> **`fn0800_3D40` control flow** (`reko/segments/UNBTECH_0800.asm:7300`): saves the cursor
> (`0x538C:0xA44B` / `0x538E:0xA44D`), optionally calls the location graphics `135D:0327`,
> then runs an input loop via `1E56:0D1D` — **arrows** adjust the saved cursor, **SPACE
> (0x20)** exits. (`w014A` is not written here; verified semantics = main-loop world-render
> gate, `!=0` renders the map; see `main-loop.md`.) Drawing is done by `0800:3FAE` (map strips + `2DA8` unit cells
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
#### View A — world-map overhead (`fn0800_3D40` → `0800:3FAE`) — verified 2026-12-17

`fn0800_3D40` (`0800:7300`):
- allocates 0x12 stack, sets **`[014C]=1`** (`0800:7306`), saves cursor twice
  (`bp-4/6` live, `bp-A/E` originals), optionally calls `135D:0327` when
  `[538A]:D346≠0`; loops `3FAE → 1E56:0D1D(key normalize) → key handling`.
- **Exit path:** restores saved cursor; if `D346==0` refreshes a **3×3 unit-cell
  block**: cell index `bp-2 = (cursorX|cursorY)>>8`, `207F:104E(bp-2)`, `bp-2−=0x11`,
  for `row/col=0..2` if `[53D0:si+0x30]≠0` call **`2DA8(cellByte, 3*row+col)`**;
  clears `[53CEh+9F3h]` ×3 to FF, calls `1DA8`. C state subset landed `cb0b264`
  (`bld_disp_0800_2da8`: `w0150` 0x55/0x21 when signed v==0x0E, `D346` 0/1, `[014C]==0`
  8 draws pos_rec/pos_save/397C/40AA; graphics body OPEN). Then `1314(cursor)`, `18EF`, `051B`,
  `1F3D:06C3`, `4CAC(1)`, `1E56:0388`, `[014C]=0`, optional `135D:0327`.

`fn0800_3FAE` (`0800:7576`) — **no BTSTATS.CMP load/reference anywhere**:
1. **Clear/setup**: `207F:1FBE` clears A000/B800 per adapter; `[bp-18]=0x90`
   (filler for staging bytes `<0x90`); cursor origin clamped:
   `colBase = clamp(((A44B&0x0F00)>>8)−2, 0, 0x0B)`,
   `rowBase = clamp(((A44D&0xF000)>>8)−0x10, 0, 0xD0)`,
   fog base `[bp-32h] = rowBase*8 + colBase`. No video-mode/palette change.
2. **Combat/star-map branch (`D346≠0`)**: copies 0x1080 bytes
   `[53FA:101D]→[53C6:644B]`, fills 0x3C0 bytes at `[53C6:244B]` with
   `D34E−0x30`, calls `207F:1F04(0x150)`, then joins the 24×40 pass.
3. **Map strips**: 3 bands `[bp-2E]=0,0x10,0x20` × 5 strips `[bp-2A]=0..4`.
   Each sets `A44B=colBase<<8`, `A44D=(rowBase+band)<<8`, calls
   `207F:104E(colBase | rowBase+band)` (8×8 pattern builders → 0x564..0x764 →
   `1886`), copies one 8×8 cell into staging via **`207F:1F04(0x14*band+8*strip)`**
   (`DS:664h` → `DS:244Bh+arg`, 8 rows ×8 B row stride 0x28, transform ≥0x90 copy,
   0x10→0x40, ≥0x20→−0x10, OR DS:424h), then advances A44B via
   `or low,0x7F; 17C5`.
   Inside each strip: a **3×3 map-cell block** from table `53D0:si+0x30` where
   `si=(colBase+strip)|((rowBase+band)<<8)−0x11`; for each nonzero cell,
   descriptor `DS:0x170+4*(3*row+col)`, `v=cellByte−1`, offsets
   `xOff=DS:0A38[v]`, `yOff=DS:0A46[v]`, `width=DS:0A54[v]`, `height=DS:0A62[v]`,
   and the image is copied into staging at `desc+yOff*8+xOff` for
   `height` rows × `width` bytes. **M5.3d correction:** the centre cell builds/loads
   `MAP<cellByte>.MTP` (`3B68/3BB6/3B22`, `28CC(1)`, conditional `28CC(2)`), not a text
   label; `1F04` row stride is `0x28`.
4. **24×40 fog-gated tile pass** (`row=0..0x17`, `col=0..0x27`; 320×192 px):
   tile = `[53C6:244B + 0x28*row + col]`; mask starts `0x80`, `sar` per
   column, reload `0x80` and increment fog index every 8 columns; fog byte =
   `[538A:bp-32h+0xCB0C]`; row advance `+0x0B` (5 consumed + 11 = 16-byte/128-bit
   row stride). Visible tiles (**M5.3d correction — old order reversed**):
   `<0x90` → TINYLAND source `[53FC:4588]+tile*0x20` seg `[53FC:458A]` stamped by `275C`;
   `≥0x90` → `45C2`→`1F51` expand 32 B into `246C:642B` then
   `275C(642B,246C,col,row)`. `275C` mode 2 stamps each 8×8 cell at byte col `col`,
   char row `row*0x140`.
5. **Bottom row + hint**: black rect `1F3D:01FB(0,0xC0,0x13F,0xC7,0)` (rows
   0xC0–0xC7); then `1F3D:00D5(str,x=0,y=0x18,fg=0F,bg=0)` with string `09F7` if
   `D346==0 && D310≠0`, else `0A16`.
6. **Cursor blink/input**: draws 2×2 rect at
   `x=((A44B>>8 &0x0F)−colBase)*64 + ((A44B&0x7F)>>1)`,
   `y=((A44D>>12 &0x0F)−rowBase)*4 + ((A44D&0x7F)>>1)` (clamped x≤0x13E,y≤0xBF),
   colour `RNG&0x0F`, redrawn until key; returns scancode in AX. **M5.3d:** one raw
   `207F:0BC0` draw is performed iff the cursor is on-screen (current C collapses timed
   blink redraws to one render per open/key); `0971` clears DX before direction-bit
   assembly. Forced non-SPACE exit occurs when `D346!=0 || D310==0`. Live GAME5 cursor
   is `0x0215/0xC035`.

#### `BTSTATS.CMP` load sites (both: `1F3D:063B` file→`3092:00A0`, then `w4FBC=0`, `207F:00D1(3056:0)`, `1F3D:049D` blit to `246C:244B`)

| Site | Filename ptr | Caller | Guard |
|------|--------------|--------|-------|
| `fn0DAB_1AFE` (`0DAB:1B58`) | `ds:0x1272` (in the status string table, file `0x3B422`) | detail view itself | `es:[4594]` load-once flag |
| `fn1467_08A8` | `ds:0x27E6` (file `0x3C996`; sits inside training narrative text but is NUL-terminated, so valid as a filename) | `fn0FDC_0008` (BLD building-entry loader, `0FDC:0077`) | same `es:[4594]` flag |

(`1F3D:063B` = asset file loader: also used e.g. in `fn0800_4621` with `ds:0x0A9A` → `246C:244B`.)
`1AFE` chain when `[5454:4594]==0`: set load-once flag, `0800:28CC(1)`, `063B(ds:1272→3092:00A0)`; then `[5456:4FBCh]=0`, `207F:00D1(0,3056)` (no-op unless tB764==0), `1F3D:049D(3092:A0→246C:244B)`. Adapter 2: `0260(244B→A800)` then `245C(0,A800,0,A000,0,0,0x28,0xC8)` full-screen; other adapters: `1F3D:0086(0xC8,0x28,0,0,246C:244B)`. `1AFE` begins `1E56:0281(4)`, `1E56:0388`; ends with `1F3D:0259` (any key).

#### View B — detail browser (`fn0DAB_1467` → `fn0DAB_1AFE`): field layout

`fn0DAB_1467` (`0DAB:1467`): header `ds:0x1174` (`Scan.../Next Unit`) via the `183B:1774`
unit-title call; mech-range units (`4..0xF`) additionally get `ds:0x1189` (`Detail Scan/Done` +
`0x1C..0x23` jump table); menu `1E56:0B5E(3)` on `ds:0x1195`; selection 1 on a mech →
`fn0DAB_1AFE(unit)` + `1631:032F(1)`, unit−− (Next Unit cycling).

`fn0DAB_1AFE` (`0DAB:1AFE`, unit mod 8 → `[bp-0x2E]`, story slot `0x7D`-stride base `0xC724`):

| Screen row/area | Content | Code |
|-----------------|---------|------|
| Header block | `ds:0x127E` = `Type :/Tons :/Pilot:/Rider:` + `Armament Loc` at **(x=0,y=0,fg=0F,bg=0)** | `1F3D:00D5` at `1C0D` |
| Field positions | header (0,0); unit name (6,0) fg0E; Tons (6,1) fg0E; Pilot (6,2) fg2; Rider (6,3) fg3 (`slot<4`); Unknown (6,2) fg2 (`slot≥4`) | `1AFE` fields |
| Unit name | formatted from story slot `3092:(0xC724+unit*0x7D)` | `207F:3B68` at `1C34`, drawn from `3092:0x12` |
| Tons | byte `[C734]` (= slot `+0x10`, tonnage — cf. Kick `tonnage÷5` from `+0x10`) | `207F:3BB6` value arg at `1C4D` |
| Pilot (unit<4) | roster name via `[C79D]*0x11+0xC614` → far ptr `[1CA/1CC]` | `1CCD` |
| Rider (unit<4) | roster name via `[C79E]`; `0xFF` → `ds:0x12AA` (`None`) | `1D2B`/`1D5D` |
| Pilot/Rider (unit≥4) | `ds:0x12AF` (`Unknown`) | `1D71` |
| 3 skill bars | `fn0DAB_1858(x=0x25, y=0/1/2, count=3/2/2, fill=-(C799-3)/-(C79A-2)/-(C79B-2))` = cell units; `1858` lights cells **from fill onward** colour4 else 2 (3×3 px cells at 8x+2..+4, 8y+3..+5, 5/row) | `1D85`…; verified 2026-12-17 |
| Armament bar | `1858(x=0x22, y=6, count=0x0A, fill=C74A + count(prop 0x33..0x55 ==0x22))` — 10 cells, 5/row | `1E28`–`1E4B`; verified |
| Armament rows (from y=6) | name x=0, loc x=0x0B, y increments per listed prop; props `0x33..0x55`, `val&0x7F` in `0x10..0x20` only; fg 0E (1 CGA), prop high bit → `bp-1A=8`/dim; weapon name `3EDB:2EC7+val*0x11` | `1E6B`–`1F83` |
| Loc column | prop-index bands → `ds:0x12BF` LA (`0x33..0x39`), `0x12C2` LT (`0x3A..0x40`), `0x12C5` RA (`0x41..0x47`), `0x12C8` RT (`0x48..0x4E`), `0x12CB` LL (`0x4F..0x50`), `0x12CE` RL (`0x51..0x52`), `0x12D1` CT (`0x53..0x54`), `0x12D4` H (`0x55`) — chosen by `>0x39/>0x40/>0x47/>0x4E/>0x50/>0x52/>0x54` tests on the prop index, **not** read from story slots (bar values live at `+0x11..+0x1B`, aux at `+0x1C..+0x23`, next row) | Ghidra `1AFE` + strings file `0x3BC6F`… (corrected 2026-10-13) |
| Actuator block | header `ds:0x12D6` at (0,0x13), labels `ds:0x12E0` at (0,0x14), condition rows x=0x0A y=0x14..0x17 fg 0F/dim (`Left Leg/Right Leg/Left Arm/Right Arm`); per row: low nibble of `[C748]/[C749]` vs `0xF`/`0`, high nibble vs `[C78D]/[C78E]` (Ghidra-confirmed structure). Outcome mapping (resolved 2026-10-13, `UNBTECH_0DAB.asm:3085` + rows `1F86–21AA` — the "enum" was position args + far-string pointers set at entry: `[bp-0x0C/0x0A]=ds:0x1265`, `[bp-0x32/0x30]=ds:0x1269`, `[bp-8/0x-6]=ds:0x126D`): nibble `0xF`/at-max → `ds:0x1265` **" OK"** (`0x0F`); `0` → `ds:0x126D` **"Gone"** (dim); else → `ds:0x1269` **"Hit"** (`0x0F`). Same bytes feed the §3.1 Kick rule | `1F86`–`21AA` (closed 2026-10-13) |
| 11 location bars | `fn0DAB_174C(x=ds:131C[i], y=ds:1332[i], armor=C735+slot*0x7D+i, aux=story[+0x1C+i] if 1306[i]≠0 else 0)` (signature `174C(x,y,armor,aux)`; **corrected 2026-12-17**): bottom rect height `aux` colour 4 (CGA 2) iff aux≠0, then upper rect height `armor` colour 2 (CGA 1) iff armor≠0, stacked without gap; heights are exact arg values (not `vb−1`). Bars map `+0x11..+0x1B` = LA/LT/LL/Head/CT/RA/RT/RL/LRT/RCT/RRT (amount-exact live 2026-11-07); positions `ds:131C`/`1332` 11 words; aux table `ds:1306` = `1C..23,0,0,0`; story base `0xC724` (tonnage slot+0x10) | verified code 0DAB:174C + live 2026-11-07 |
| Heat bar | `174C(x=0x100, y=0xB7, armor=0x1E−heat, aux=heat)`; `heat` = signed clamp 0..0x1E of `[5458:slot+0x6E]`; heat colour 4 blinks (per 174C y=0xB7 special timer at 1218/121A/121C) | verified code 2026-12-17 |
| Palette | `w4FBA==3 ? ds:0x1358 : ds:0x1348` (MCGA vs others) passes a 16-byte colour table to **`1F3D:0525`**, which loads the 16-colour palette per adapter (EGA `022A` attribute writes, Tandy `2B45`, MCGA `207F:0FEE` DAC INT 10h AX=1010h) — not an animation tick; animation counters are in the `0x134C/0x1360` chain around `2281`–`22BD` | `2281`–`22BD` |

**Exact data tables (extracted from `UNBTECH.exe` DS file base `0x3A1B0` = runtime `0x3858`;
verified against live memory 2026-12-17):**

- **View A block tables** (`DS:0A38/0A46/0A54/0A62`, 14 entries each, indexed by map-cell value−1):
  `0A38` xOff = 14×`0x00`; `0A46` yOff = 14×`0x00`; `0A54` width = `08 08 04 04 04 04 04 04 04 04 08 01 01 00`;
  `0A62` height = same `08 08 04 04 04 04 04 04 04 04 08 01 01 00`.
  `DS:0A70` block byte-lengths (13 words, indexed by value−1): `1000 1000 0400 0400 0400 0400 0400 0400 0400 0400 1000 0200 0200`.
  Label coords `DS:0A8A` = `14 17 17 17 14 10 10 10` (x), `DS:0A92` = `08 08 0C 0F 0F 0F 0C 08` (y).
- **View A 3×3 descriptor table** (`DS:0170`, nine 4-byte far pointers): records point to
  segment `0x1C6C` (file) / relocated runtime segment `0x1DE9`, offsets
  `0564, 05A4, 05E4, 0624, 0664, 06A4, 06E4, 0724, 0764` — nine 64-byte blocks filled at runtime
  by `207F:104E` (static file bytes are zero).
- **Render-segment staging scratch** (`1DE9:0424` and `1DE9:0664`, not main DS): both 64-byte
  blocks, static file zeros, runtime-filled; `207F:1F04` reads the source nibble cell at
  `1DE9:0664` and OR-mask byte at `1DE9:0424` (values ≥0x90 copy, 0x10→0x40, 0x20..0x8F→−0x10),
  writing 8 rows ×8 B into `1DE9:244B+arg` with 0x20-byte row stride (live world map: both 64/64
  nonzero after use).
- **View B tables:** `DS:1306` 11 words = `001C 001D 001E 001F 0020 0021 0022 0023 0000 0000 0000`
  (aux byte offsets for bars 0–7). `DS:131C` 11 words = `00F8 00D0 00E0 00C0 00C0 0088 00B0 00A0
  0110 0120 0130` (X). `DS:1332` 11 words = `0057 0037 0097 001F 0047 0057 0037 0097 0087 008F 0087`
  (Y). `DS:1348` 16-byte EGA/Tandy palette = `00 00 02 03 04 09 06 07 08 01 0A 0B 0C 0D 0E 0F`.
  `DS:1358` 32-byte MCGA DAC table = 16 two-byte entries `00 00 00 00 60 04 65 03 20 06 57 03 30 06 55 05
  44 04 36 02 73 05 77 04 32 07 47 07 72 07 77 07` (`207F:0FEE` splits each entry into 3 six-bit
  DAC components through the mapping table at `207F:0A459`). `DS:1378` 4 bytes = `06 04 0C 04`;
  `DS:137C` 4 words = `0630 0620 0732 0620` (cycled into `[134C]`/`[1360]` every 16 passes).
- **Path tables (combat):** `DS:3B06` 16 bytes =
  `08 01 02 00 07 00 03 00 06 05 04 00 09 03 0C 06` (glyph char indexed `(dy+1)*4+(dx+1)`);
  `DS:3B12` 4 bytes = `09 03 0C 06` (tile-property bit masks indexed by `(y&1)*2+(x&1)`).
  `183B:193B` tile property byte comes from `[5622]:0x7AD + [09ED] + ((y>>1)*24 + ((x-13)>>1))`
  (not a fog mask): search cost is 1 if order-row byte ==2 or property ≥0x40, else 2 when
  `property & mask` is set (and 3 when property high nibble ==0x20), else 1.

> **Note (corrected 2026-11-07 — base was `0xC724`, bar args resolved live):** the
> 11-bar loop reads CURRENT armour at story `+0x11..+0x1B` (upper/colour-2 rect height = armor
> value) plus an aux byte at `+0x1C..+0x23` (`1706` aux table; bottom/colour-4 rect height =
> aux value; battle-updated, semantics open — fresh `[0,0,0,1,1,0,0,0]`, mid-battle
> `[2,3,0,0,0,0,1,1]`). Corrected 2026-12-17: heights are exact arg values, not `vb−1`.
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
  `0B5E` convention (updated 2026-12-17; see "Window/menu UI engine" below): `u16 menu(id)`
  record at `[56DE]:0x90 + id*0x10` (+2 row Y offset, +4 highlight width, +6 row count,
  +8 selection, +0xC highlight colour). Up `0xFFB8`/Down `0xFFB0` adjust selection with
  0-based wraparound; **Enter (`0x0D`)/Space (`0x20`) confirm** and write selection at
  record+8; **ESC (`0x1B`) is ignored** (the restore branch is unreachable). Handler-map
  pairing below is by position = the returned 0-based index.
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
- **Adapter-2 (EGA) text render**: `1E56:03F5` → `1F3D:00D5` → `2251` writes 8×8 font glyphs directly into `A000`; `0377` is an optional object/tile blitter, not the text renderer.


## Minimal world-map render slice plan (read-only audit 2026-12-19; corrected anchors)

- **Address space:** `1314`/`13D9`/`18EF` are `207F` routines (there is no `fn0800_1314`;
  `1CD3:1314` is only a BLD UI `2DA8` call site). Reko `246C` = runtime `1DE9` render
  segment; its EXE image starts file `0x1FAC0` (`runtime_phys = file - 0x1C30`; check
  `TABLE_0971_DIR16` file `0x1FD00` = `1DE9:0240`). **Corrected static anchors** (earlier
  audit offsets were 0x400 too low): `TABLE_1DE9_209D` file `0x21B5D` len 64 sha
  `e3a878f2…`, `TABLE_1DE9_211D` file `0x21BDD` len 32 sha `513e0371…`,
  `TABLE_1DE9_213D` file `0x21BFD` len 32 sha `d81bed15…` — byte-identical to both
  tracked runtime map segments and now fixture anchors. Do not anchor `0x424`/`0x664`
  (zero in EXE, runtime-filled) or the `0xC1D` block (overlaps the runtime MTP buffer at
  `0x101D`).
- **Verified per-frame pipeline (EGA `tB764=2`):** main loop Phase 5 runs `207F:1314`
  (9× `13D9` rebuilds the 24×24 property window at `1DE9:7AD`, grid1 `0x424`/grid2 `0x664`,
  template `0xC1D+grid1*64`, tables `0x211D`/`0x213D`, block `0x209D`) → `207F:18EF`
  (13 tile rows × 13 full tiles + one half-width side byte, with 8-px partial rows by Y
  parity; 182 painter calls; mode-2 mapping `1C83=13` always, `1BDF=13` iff Y odd else 0,
  `1B71=156 (+13 iff Y even)`; **tile = property byte** (`A400+prop*32`; ASM `prop<<8`
  then three `shr dx,1`; **earlier `tile=prop>>3` audit note was wrong**), dest stride
  `0x28`) → `1F3D:06C3`→`207F:245C`→`24D7` commits `AC00`
  cols 13..39 to `A000` (27 B/row × 200; 4-plane write mode 1). `1DF8` writes
  `[09ED]/[09EF]/[09F1]`; no RNG in this chain. `0800:051B` paints the marker/unit layer
  into `AC00` separately; the EGA left-panel writer is OPEN.
- **C inventory / gaps (at audit time; W0/W1 landed below):** exact `battle_map_13d9` / `battle_map_rebuild_1314` /
  `battle_map_update_base` exist but require `raw_len >= 0x3000`; world-map `grid1` values
  `0x90..0x9F` reach template offsets `0x301D..0x33DD`, so the current cap is too small for
  world rendering (needs 64K segment model). Missing: `18EF` composer, `A400` atlas
  builder/`0260` planar expander, planar→chunky conversion, per-plane `24D7` wrapper, and
  the `phase_render` world call (at audit time heartbeat). `world.c` originally discarded raw
  MTP tile bytes after parsing (now retains `WorldMap.raw_tiles`; M2.1/M2.2 landed 2026-12-22). **OPEN decode links:** `A400` atlas source chain (which
  writer / `MAP.ICN` vs `MAP.MTP`; naive 16-tile layout matched 0/240), `0x424`/`0x664`
  population (`0800:2EF0` ramp `0x90++` per 8×8 block; `0x10` grid source unmapped),
  left-panel EGA writer, cursor/unit/marker overlay, movement/scroll, palette loader
  `1F3D:0525`.
- **Proposed slices:** **W0** expose the map-window core with a 64K segment
  (`map_window_13d9/rebuild/base_1df8`) preserving v25/`ai_diff`; **W1**
  `render_world_compose` / `render_world_commit` / `render_planar_to_chunky` with caller-owned
  `A400` + prop window and the exact `18EF` loop; **W2** CLI `--render-world MAP1 OUT.ppm`
  and optional `phase_render` world path when `loop_world_map()!=NULL && w014A!=0`
  (heartbeat otherwise); **W3** capture/differential fixture (`1DE9` full segment, `A400`,
  `AC00`, `A000`, cursor) with AC00/A000 byte equality. Gates: G1 synthetic call census/
  parity/stride, G2 boundary blocks, G3 commit/planar→chunky, G4 capture diff.
- **Reference hashes (not gates yet):** live coherent `map_plane{0..3}.bin` set has AC strip
  FNV `0x97f0ee3e`, full chunky `A000` `0xfa1baa06`, map region `0x3622a872`, left panel
  `0xa50bcf3d`, `A400` `0x65552d71`; cursor/inputs for the 11:55 session were not recorded
  (input-side `0x0215/0xC033` in live-capture4/v2 is a different state), so they cannot be
  pinned until staging matches. The 11:39 `plane*.bin` set is incoherent
  (`AC00` vs `A000` differ 15877/21600) and must not be paired.
- **HARNESS boundaries:** staged `1DE9` segment and `A400` atlas, black left panel, no
  cursor/unit/marker sprites or animation, adapter 2 only; all decode links above OPEN.
- **W0/W1 landed (`aa362d1`, 2026-12-19):** new `map_window.c/.h` 64K core
  (`map_window_13d9`/`rebuild_1314`/`base_1df8`/`base_calc`; 16-bit offset wrap,
  bounds-guarded; battle wrappers delegate, `battle_map_13d9` public; `battle.c` embeds
  private `MAP_WINDOW_EMBEDDED` copy for playtest helpers linking battle.c+combat.c only).
  `render.c/.h` implements `render_world_compose`/`render_world_compose_stats` (exact
  182-call `18EF` walk: wrappers push/pop DI, `1C83=13`, `1BDF=13` iff Y odd else 0,
  `1B71=156/169`, GC[5]=2/GC[8]=0 latch 4-plane byte copy, `tile=prop` (`A400+prop*32`;
  **earlier `tile=prop>>3` audit note wrong**), only cols 13..39/rows 0..199 written),
  `render_world_commit` (24D7 mode-2 clamp + 4-plane 27 B/row×200 copy), and
  `render_planar_to_chunky`. Live A400/AC00 capture at X odd/Y odd: 155/156 body blocks
  exact A400 tile copies (tile ids 15..249; observed not gate). New `selftest_world_compose`
  group **36** (36 OK data/no-data; 35 prior/26 BLD pins unchanged): W0 64K grid1
  0x90/0x9F, 0x3000 cap guard, edge coords, wrapper parity, byte-guarded 1DF8; W1 five
  cursor parities vs literal reference walk, census, exact map-region coverage/no strays,
  commit, chunky. **W1a landed (`ffc9157`):** `render_expand_0260` (0x1F40 source bytes,
  4/loop -> four planes 0..0x1F3F, tiles 0xFA..0xFF untouched), `render_icn_load` (`063B`
  prefix + `049D` fmt1 `22F8`/fmt2 exact `2368`), `render_a400_from_icn`, and exact
  `decode_col_major_2368` in assets.c/.h. Live gate: BTTLTECH.ICN decode+0260 vs live A400
  planes 0..3 differs 0/9/4/2 bytes, all in animated tiles 105/111/113; decode FNVs
  BTTLTECH `0xc3537ad1`, MAP `0x8c561185`, STARLEAG `0xb83e5cdc`. Legacy `decode_col_major`
  is NOT exact vs `2368` (BTTITLE.CMP exact FNV `0x5e04241e` vs legacy pin `0x0ab25950`);
  old ring-2 fmt2 pins preserved untouched. fmt2 exact by ASM but no shipped fmt2 ICN live
  gate. New group **37** `selftest_world_icn` (36 prior + 26 BLD pins unchanged).
  `phase_render` remained heartbeat at W1a time; M2.1/M2.2 landed 2026-12-22 (see below), W3
  capture/left panel/sprites OPEN.


### World-map render deep audit — A400 atlas, block grids, W2/W3 fixture plan (2026-12-19)

- **A400 atlas source chain (verified):** asset load `1F3D:063B` reads the u16 length
  prefix then `raw[2:]`; `1F3D:049D` takes format byte `==1` → `207F:22F8` row-major (else
  `207F:2368` column-major), producing a fixed 32000-byte nibble-packed buffer (2 px/byte,
  high nibble even pixel). `207F:0260` expands **0x1F40 nibble bytes into 4 EGA planes at
  `dstSeg:0..0x1F3F` (8000 B/plane = 250 32-byte tiles; tiles `0xFA..0xFF` stay stale)**,
  write-mode 2, bit p → plane p. Tile index is **linear 32-byte planar chunks = 128-byte
  nibble chunks** (not a 16-tiles/row sheet view). `MAP*.MTP` never reaches A400: MTP
  loads `246C:101D` tiles + name/block/slot tables only.
  - **World-map A400 = `BTTLTECH.ICN`** via `0800:4621` (DS:0xA9A, called from `0800:2DA8`
    tail and `320B`/`32B3`); `MAP.ICN` → `135D:055A` is the overhead/star-map screen (also
    loads MAP15.MTP + 0x664 ramp); `STARLEAG.ICN` → `135D:0004`; `DESTRUCT.ICN` only map
    `0x0B`. `0800:240B`/`207F:0A9F` overwrites the 10 animated tiles `DS:0x4B0` =
    `57 58 59 5A 5B 69 6A 6B 6F 71` when `[3988]==0`.
  - **Live proof:** shipped `BTTLTECH.ICN` + `22F8` + `0260` matches the coherent 11:55
    live A400 page in planes 0/1/2/3 with differing bytes **0/9/4/2**, all in animated
    tiles **105,111,113** (members of the DS:0x4B0 list); this independently confirms the
    source chain and tile-linear layout. Live A400 hash `0x65552d71` is **FNV-1a over the
    four live planes × 0x2000 in plane order** (re-verified; an earlier independent test
    used the wrong FNV offset basis).
- **`0x424`/`0x664` block grids + tile-type table (verified):** nine 0x40-byte cells at
  `1DE9:0x564..0x7A3` pointed by `DS:0x170[0..8]`; `0x664` = centre of primary 3×3,
  `0x424` = centre of shadow window (0x324..0x563). `0x424` is the **bit-7-cleared copy**
  of `0x664` through `207F:1886` + `1DE9:9F3`/`11BB` (`value-0x80` at `0x1CEC3` bytes
  `8A D8 80 EB 80 C3`), so the observed `0x10..0x1F` shadow is not a separate ramp.
  `0800:2DA8` writes the `0x90++` per-block ramp into `DS:0x170[arg6]` (world paths pass
  `arg6=4`); `135D:055A`/`079C` fill `0x664` 0x90..0xCF; `207F:104E`/`0BFB` segment the
  static tile-type/region map `1DE9:0xB0B` (768 B, 703 nonzero, file `0x205CB`, fixture
  anchor `TABLE_1DE9_B0B_TILE_TYPES`, byte-identical to both runtime fixtures; **geometry
  OPEN — the old 24×24 label is inconsistent with 768 B**; block-corner reads use row stride
  0x10). **No MTP
  raw-tile → grid-code mapping exists** (exhaustive reader grep). `0x424/0x664` are zero in
  the EXE image (runtime-filled; do not anchor). The exact historical grid population
  sequence remains OPEN; a capture-first route is recommended.
- **W2/W3 fixture plan:** minimal deterministic capture (adapter 2, `w014A!=0`, animation
  parked) = full `1DE9` 64K segment (minimum `0..0x2FFF` + `09ED/09EF/09F1` + `101D..111C` +
  `A44B/A44D` cursor + `A461/A561` names optional), `A400` 4 planes ×0x2000, `AC00` 4
  planes (or map region), `A000` 4 planes, cursor `A44B/A44D`, `w5800` phase, map/party/
  adapter. Existing coherent 11:55 `viewport-live/map_plane{0..3}.bin` can gate `24D7`
  commit/chunky/`0260` now; 11:39 set is incoherent (AC00 vs A000 differ 15877/21600) and
  must not be paired. Cursor `A44B/A44D` **is** recorded in `live-capture4/base_cursor.bin`
  and `fixtures/runtime/ai_round_game5_v2.json` (`0x0215/0xC033`) — but that is input-side,
  not the 11:55 world session; W3 should stage cursor as a parameter or capture a same-frame
  set. Reference hashes (all reproducible from the 11:55 coherent set): full chunky A000
  `0xfa1baa06`, map region `0x3622a872`, left panel `0xa50bcf3d`, A400 `0x65552d71`, AC strip
  `0x97f0ee3e` (row-major per-row/per-plane `AC00[p][y*40+13:y*40+40]`; earlier
  “not reproducible” note was stale).
- **Recommended order (updated):** W0 64K map-window core DONE + W1b `18EF` composer/commit/
  chunky DONE (`aa362d1`) + W1a `render_icn_load`/`expand_0260` DONE (`ffc9157`) → W3a
  capture-first fresh MAP1 frame (dither staging) → W2 CLI/world hook → later `104E/0BFB`
  block-grid population from static `0xB0B`.


### Block-grid derivation audit — dither dependency + minimal W3a capture (2026-12-19)

**Verdict: a byte-exact fresh MAP1 world frame is NOT derivable from shipped data alone.**
- **`1DE9:B0B`:** 768 B static tile-type/region map (file `0x205CB`, fixture anchor
  `TABLE_1DE9_B0B_TILE_TYPES`; 703 nonzero, 62 distinct values 0..0x50; live segment
  byte-identical). Old "24×24" label is inconsistent (576 ≠ 768); only verified indexing =
  block-corner row stride 0x10.
- **`207F:104E` / `0BFB`:** `wArg04` (world path `(A44B|A44D)>>8`) reads a 4×4 corner window
  at `0xAFA+wArg04` = `B0B + (wArg04−0x11)` with `corner(r,c)=[0xAFA+wArg04+r*0x10+c]`.
  The nine 0x40-byte cells at `0x564+0x40*k` come from overlapping 2×2 corner groups
  (row-major `k=r*3+c`). `0BFB` clears 0x28 words to 0xFF, restores corners, midpoint-
  subdivides edges (`0D07` top/bottom, `0D79` left/right, `0DF8` interior ring) using
  dither offsets from `[0x9FB + [0x9F9]]` seeded/incremented per edge, and stores only high
  nibbles (`&0xF0F0`). Live cursor `A44B=0x0215/A44D=0xC033` → `w=0xC2`; a Python replica
  matches the captured NW corner of all nine cells and top row/left column **68/72 each**
  (4 misses per edge are the 4×4 party-marker bytes in centre cell 4).
- **Blocker = RNG-filled dither table:** `0800:50C8` fills exactly 0x100 bytes at
  `1DE9:9FB..0xAFA` from `207F:0BC0` (one byte per draw) at main-loop entry. It depends on
  play-history RNG state; live captures share one table but it is not a shipped-data
  constant. Zeroing it changes emitted high-nibble codes 7/9 cells (top edge) and 8/9
  (left edge). `A44B/A44D` position also feeds `wArg04`.
- **Grid writers:** `0800:2DA8` writes the `0x90++` ramp into `DS:0x170[arg6]` (world
  `arg6=4` → `0x664`; live centre 4×4 = 90..9f); `207F:1886` calls `11BB` nine times to
  make the `0x424` shadow (values ≥0x80 → `value-0x80`; else edge-connection bits
  N/E/S/W via `[si±1]`/`[si±8]`); `135D:055A/079C` fill 0x564..0x7A3 with 0xD1 and 0x664
  top-left 3×4 with 0x90..0x9B in overhead/star-map path. `1314` reproduces the live
  0x7AD property window 576/576 with cursor staged. OPEN: `0DF8` ring-walk exact replica,
  party-marker bounds local, `0x9F9` indexing past 0xFF, B0B 2-D geometry, `0x101D`
  overlap state.
- **Minimal W3a capture (capture-first required):** 256-byte dither table `1DE9:9FB..AFA`,
  `A44B/A44D` cursor, party position/units, adapter `tB764`, map id, `A400` 4 planes and
  `AC00` (or map region) for render gate; full 64K `1DE9` if templates `0x301D..0x341D`
  and MTP `0x101D..` are to be covered. With dither staged, `0x564..0x7A3`/0x424/0x7AD
  are derivable and checkable. Implementation needs `map_window` `104E/0BFB/0D07/0D79/0DF8/
  1886/11BB` + 2DA8 marker helper with dither as explicit 256-byte parameter, and `world.c`
  retaining raw MTP tile bytes for the 0x101D overlap; fixture manifest/tests as above.
  **Correction (2026-12-22):** real fresh new-game cursor is `0x0C45/0xC019` on MAP1; the
  old `0x0C3C/0xC04F` is building-entry staging. Normal new-game dither is deterministic
  from EXE seed `04 03 02` + 256 draws (`50C8`), and 0x664/0x424/0x564 grids derive from
  MAP1 load + static B0B; capture-first remains recommended for a byte-exact iris gate
  until `104E/0BFB/0DF8` are implemented. Capture 0x3000 vs full 64K applies only to W3a.

### W3a capture feasibility audit (read-only 2026-12-19)

**Verdict: no existing artifact is a complete W3a capture.** Two useful partial sets are
disjoint and from different game states:
- **Outputs only:** `/mnt/data/opencode/viewport-live/map_plane{0..3}.bin` (2026-12-17
  11:55) coherent same-instant 4×64K VRAM plane dumps; FNV-1a-32 per plane `f9e43459`/
  `3958c23a`/`b224948f`/`81ddc098`; AC00 strip equals A000 strip **21600/21600 bytes**
  (literal 24D7 identity); gates commit/chunky/A400-0260. All documented hashes are
  reproducible: A400 `0x65552d71` (4 planes `[0x4000:0x6000]` plane-major), chunky A000
  `0xfa1baa06` (320×200 EGA index, MSB=leftmost), map region `0x3622a872` (x=104..319),
  left panel `0xa50bcf3d` (x=0..103), AC strip `0x97f0ee3e` (for each y, each plane p,
  `AC00[p][y*40+13:y*40+40]`). No `1DE9` segment, cursor, party, adapter record; cursor is
  not recoverable; prop window only partially recoverable (155/156 body blocks match A400
  tiles at X odd/Y odd, 153 unique tile ids 16..249; ~156/576 window entries visible).
  `map_mcp.png` palette not recorded → colour pairing unverified.
- **Inputs only:** `/mnt/data/opencode/live-capture4/base_*` and tracked
  `fixtures/runtime/ai_round_game5_v2.json` (2026-12-18): `1DE9:0..0x2FFF` (identical
  segment/props), cursor `0x0215/0xC033`, dither `9FB..AFA`, grids, party records; no VRAM.
  Assembling 64K = v2 segment + static EXE `1DE9:0x3000..` (file `0x22AC0..`) with cursor
  `0x0215/0xC033` reproduces captured prop window **576/576**, block codes `0x7A4..0x7AC`
  **9/9**, `0x2CD..0x2D2` **6/6** (runnable from tracked fixtures). Cross-pairing the v2
  prop/cursor against 11:55 AC00 fails (24 803 differing plane bytes) — never pair.
- **Do not pair:** 11:39 `plane*.bin` (5723/21600 AC/A0 equal, 15877 differ; mtimes 116 ms
  span), `live-snapshot.txt` (11:24, hash definition unrecorded, nonzero counts match no
  11:55 plane), `mode13_fb/staging` (13:06, different state; staging `1DE9:244B..A14B`
  misses cursor at A44B; fb differs 62 843/64 000 from 11:55 chunky), `renders/*` (ensemble:
  `ac00.bin` is **`1DE9:0xAC00` = phys 0x28A90**, not composition segment `0xAC00` =
  phys 0xAC000; 6818/8192 zero, sparse, matches no VRAM AC00 plane; `render_capture.py`
  and `render_diff.py` AC00 "composition-plane" gate is on the wrong buffer; `a000.bin`
  is mode-13h chain-4 linear top 32768, not 4 planes; no full segment; staging ends
  `0xA14A`). No full 64K `1DE9` artifact exists under `/mnt/data/opencode` (only 65 536-byte
  files are planes; largest segment fixtures are 12288 B).
- **Minimal honest W3a capture:** one paused same-frame dump: `1DE9` 64K (`0x1DE90`),
  `2A0F` 64K (`0x2A0F0`), four GC[4]-selected VRAM planes (`0xA0000`; set GC4 via IO ports
  0x3CE/0x3CF `write_io_port(0x3CE,4); write_io_port(0x3CF,p)`, restore), registers,
  video mode, palette, screenshot, metadata (cursor `1DE9:A44B/A44D`, `tB764`, `w4FBA`/
  `w4FBC`, `w014A` at `0x3858:014A`=`0x386CA`, `w5800`, `w3988`, map/route, party,
  timestamp, emulator sha). Existing `render_capture.py` cannot do it (only staging
  `1DE9:244B`, misaddressed `1DE9:AC00`, A000 mode-13h). A headless Spice86 run is
  feasible (`--HeadlessMode Minimal --NoGui --McpHttpPort 8086`) but repo binary
  `bin/Debug/net10.0/UNBATTLETECH.dll` is dated 2026-11-07 vs newer MCP source; no emulator
  was running; audit did not run it.
- **Proposed fixture/gate:** local `/mnt/data/opencode/w3a-world-map1/` (seg_1de9 64K,
  seg_2a0f 64K, plane0..3 64K, meta.json, explain.json) or tracked JSON with 64K segment +
  4×0x2000 pages. Gate: `verify_fixture.py` sizes/shas + structural checks (`meta.cursor` ==
  seg[0xA44B..], `tB764`==seg[0xB764], `w5800`==seg[0x5800], AC strip==A000 strip 21600/
  21600, per-capture chunky FNV, dither 256 B). C future-group `selftest_world_capture`
  (loud skip if absent): G1 `1314` prop/blocks/regs exact (already satisfiable from v2);
  G2 `18EF` compose vs captured AC00 except pinned explain cells (party marker at (208,88)
  observed, 155/156 body blocks); G3 `24D7` commit == captured A000 strip (11:55 satisfies
  21600/21600); G4 chunky FNV per capture; future G5 derive 0x424/0x664 from static B0B +
  captured dither/cursor. Gate vs observed: dither/RNG staged, prop recovery/party marker/
  animation phase observed-only; marker-overlay geometry (`0800:051B`) OPEN for expected-diff
  mask; `renders/*/ac00.bin` true identity OPEN. Owner decisions: fresh MAP1 vs GAME5, full
  64K vs 0x3000, stage dither vs boot replay, track vs local optional, fixed cursor parity.

### M2.1/M2.2 block grids + phase_render MAP1 paint — landed 2026-12-22 (`465cf0a`, CLI fix `b95f11f`)

- **Code:** `map_window.c/.h` adds explicit-segment `map_window_stage_dither`,
  `map_window_104e_corners`, `map_window_0bfb` (0D07/0D79/0DF8), `map_window_104e` (9 cells +
  1886), `map_window_1886`, `map_window_11bb`, `map_window_block_ramp`; constants 0x2D3/0x324/
  0x564/0x9F9/0x9FB/B0B/0x424/0x664. `render_world_paint` = 1314→18EF→06C3/245C/24D7→
  planar→chunky. `loop_world_render_init/paint/paint_frames/render_world_cli`; `phase_render`
  paints when `w014A!=0`, world loaded and no quiz/BLD/prompt owns `g_fb`. World segment staging:
  static EXE image, raw MTP at 0x101D (`WorldMap.raw_tiles`), 50C8 dither from runtime, exact
  4DC7 order 104E(w) → 2DA8(4,1) ramp 0x664 (+header origin) → 1886 shadow; cursor block-window
  changes run the exact 32B3/3D40 104E → per-static-cell 2DA8 → 1886 refresh; A400 cached from
  BTTLTECH.ICN. CLI `--render-world MAP1 --out FILE.ppm` (seeds 50C8 dither from 04 03 02; PPM md5
  `c0067d448630bb05953802f108af1551`, full-frame FNV `96cb3402` matching fresh full paint; earlier
  b417… CLI omitted dither and was garbage — fixed b95f11f).
- **Verified:** 104E subdivision-list region matches v2 capture byte-exactly; B0B/dither stay
  pristine; 1314 reproduces v2 prop window 576/576; dither seed FNV C4701A84; corrected fresh MAP1
  pins: map-only `DE4150AE`, map+overlay `89554320`, full (map+overlay+panel) `96CB3402`, panel
  `7DF2D70B`; deterministic and cursor-sensitive. Live 11:55 coherent planes and `map_mcp.png`
  are the same fresh frame after the resident 2FE8:0 palette fold: raw chunky `FA1BAA06` / map
  `3622A872` / left `A50BCF3D` match the live 4-plane capture 64000/64000, mapped full `3C775705`
  / map `20C3C435` match `map_mcp.png` 64000/64000 (A400 65552D71 diff 15 animated bytes; AC strip
  97F0EE3E; 24D7 AC strip==A000 strip 0 rows differ). Real SDL: INFOCOM→title→prompt Yes→O15→
  **visible MAP1 city/palace with on-foot party**; Right scrolls and repaints changed frame.
- **OPEN/HARNESS:** fresh W3a exact frame differential CLOSED 2026-12-27 (see Fresh-start
  correction below); `0x9F9` dither-index high byte/fill values, B0B 2-D geometry, party-marker
  bounds / `[53D0]:0x30+si` marker table (static table `2965:0030`/EXE 0x2B2B0 decoded M4.4b1
  `743530c`), left EGA panel cols 0..12 (closed M2.3a), cursor/unit/marker sprites, tile/NPC
  animation, palette loader 0525, 0x101D overlap state; A400 cache per session;
  static template from EXE image. New selftest group **46** `selftest_world_paint` (46 OK
  data/no-data, 34 skips no-data).

### M2.3/M2.4 remaining visual audit — map overlay, left panel, sprites/animation (read-only, 2026-12-23)

**Naming correction (refined 2026-12-27e):** `1CD3:17C6` is the window-7 helper
(`1E56:0281(7)` + `0388` clear + `1E56:0004(0)` 9-patch frame 0), **not** a world-map or BLD
renderer/dispatcher; the main loop calls it for the world entry prompt and failure prompts.
World movement is `0800:17BB/186F/191B`; BLD entry scene clips use `DS:0x141A` →
`0800:48B7`.

- **Per-spin world order (EGA, `w014A!=0`):** `1314 → 18EF → 051B → 06C3`, then `240B`
  every active render spin, `24C2` every 3rd spin, `1CD3:17C6`. Active spins are gated by
  the main-loop idle counter: `[bp-0x1A]=0x0A` reload + 11 no-key retraces per spin
  (~157 ms min; key immediate; see main-loop.md 2026-12-27g). Base terrain is `18EF` only; `051B`/`2A93`
  paint overlays into the same `AC00` composition page before `06C3` (`245C(0,AC00,0,
  A000,0x0D,0,0x1B,200)` commits only cols 13..39). Left panel cols 0..12 is orthogonal.
- **Marker overlay `0800:2A93`:** walks 64 arrays `D457/D497/D4D7/D517` (id/high bits/X/Y):
  `X=D4D7|((D497&0x0F)<<8)`, `Y=D517|((D497&0xF0)<<8)`, cursor-relative cull window
  (`relX -0x73..+0xA7` via sign-extended imm8 `8Dh`, `relY 0xF080..0x0F98`, plus
  borrow checks 0x80/0xF80 partially OPEN), `x<<=3,y<<=3`, descriptor `[539E]+39FA+id*4`,
  paint `0377` dst `AC00`; animated ids
  `(id&0x7E)==0x7C` toggle bit0 each call — only `0x7C↔0x7D` (M3.3b correction: 0x7E/0x7F
  do not match the mask). Writer `183B:27C9`
  appends ids/coords/counter (`D557` wraps 0x3F→0). Marker identities: Fire_Large/Small,
  Impact_Small/Large, Locust/Commando wrecks (0x7C..0x81).
- **`0800:051B` unit layers:** party records 0..7 gated `C614[i*0x11]!=FF && C620[i*0x11]>=8`
  drawn from compiled screen tables `DS:2AE/2BE` (unit0 at px `(0xD0,0x60)` = (208,96));
  8 story/NPC records 0x10..0x17 gated `pos_rec[slot].b9 == 0` (`[D1F9+slot*0x1A]` aliases
  `D399`; drawn only while b9==0); each uses `relX=X−cursor+0x1A`, `relY=Y−cursor+0x0C`,
  same-page 13×13 tests (`relX 0x0D..0x27`, `relY 0..0x18`), shared signed cull
  (`relX -0x73..+0xA7`, `relY 0xF080..0x0F98`, fixed 2026-12-27i), then
  `(relX&0x7F)<<3`/`(relY&0x7F)<<3` at descriptor `409A[slot]+D55E[slot]` (D55E=0xFE;
  `409A[16..23]` aliases `40AA`/`40A6[4..11]`=0x10 → 0x10E; 24C2 stream may advance it e.g.
  0x14 → 0x112); 4 story-gated fade descriptors;
  recompute party positions `400C/403E/4072` and story `4004/4036/406A` via `191B` with
  formation tables (file 0x3DBC6: party X `{0,0,0,1,-1,1,-1,1}`, Y `{0,-1,1,0,0,-1,1,1}`;
  story X `{0,0,3,-3}`, Y `{-2,4,1,1}`); `[398E]!=0` descriptor pass OPEN.
  Fresh new game: no `051B` call in 4DC7 itself; on the next main-loop spin party slot 0
  reads `409E[0]+D562[0] = 409A[4]+D55E[4] = 0x10+0x96 = 0xA6` (8×8 on-foot descriptor) at
  (208,96), not `409A[0]+D55E[0]` (descriptor 0 = Locust). No cursor bracket exists in audited
  code (`1DF8` only computes tile/prop offsets); party formation is the visual anchor, map
  scrolls beneath.
- **Left EGA panel (104 px, cols 0..12):** window 3 `(1,13,11,11)` + window 4
  `(1,1,11,11)`, O15 at (8,8); routines `0800:4CAC` select/clear/frame window3 + "BDC"
  DS:0x0ACA at (9,13) fg0F + unit rows `4AA6` + `1631:1FDF` C-Bills; `0800:4AA6` pilot
  names table DS:0x1CA col1 rows `0x0E+2i`, bars via `4BC1` (`1F3D:031C` colours 0x0E/3);
  `1631:1FDF` "C-Bills:" at row22 + green value row23 via `3BD2`; persists across map
  repaints (world path only writes cols 13..39). Verified FNV-1a left-panel gates:
  `map_mcp.png` (Jason,35cr) `a50bcf3d` = 11:55 A000 planes 20800/20800; `game5_loaded`
  (Jason/Rex/Russ,57cr) `76b828f9`; `title_key` (fresh 20cr+O15) `fa254ea7`; `walk1`
  (after one Down, "South") `af82112f`. All data/strings/fonts shipped. Direction-label
  consumer landed 2026-12-27c (0800:00B3..00E3 into window4 via 1E56:03F5; see landed section).
- **Sprites/animation:** `MECHSHAP.CMP` exact format 0x02 `2368`; `1F3D:070A` extracts
  376 ids ranges into `[56FC]:39FA`; 0x92..0x9D = 12 sprites of 24×24 at staging
  `(24*i,48)`. Pixel extraction not yet implemented (not actually blocked; `startup_decode_cmp`
  routes 2368). Facing streams `0800:1732` table **16 streams × 8 bytes = 128 B** at file
  0x2B4F0; slot0 dir0 cycles ids 0,1,2,3 (`FD 00 / 00 01 02 03 / FE 05`), dir2=6,7,4,5 etc.
  **Stream ops corrected (M2.3c):** `0xFD n` stores n into `[53BE]:396C+slot` (direction
  marker) and returns the next byte — it does NOT skip n bytes; `0xFE n` subtracts n from
  `[1F6]` at the count byte (no advance); `0xFF` is `dec [1F6]` then re-read (latent
  infinite loop; no shipped stream contains it, C bounded returns 0). "2-frame walk" is
  wrong (4-id cycle incl. stand; roles per id OPEN). `D55E`/`409A` layer indexing (0800:051B):
  party uses `409E[i]=409A[4+i]` + `D562[i]=D55E[4+i]` (i=0..7); story/fade slots use
  `409A[i]+D55E[i]` (i=0..3); NPC slots 0x10..0x17 use `409A[slot]+D55E[slot]` with D55E=0xFE.
  Fresh 4DC7 sets 409A[4..11]=0x10, D55E[4]=0x96, random fills D55E[0..3]/[0xC..0xF], NPC
  0xFE → party descriptor 0xA6. **409A aliases (2026-12-27i):** `409A[12..23] == 40A6[0..11]`
  and `409A[16..23] == 40AA[0..7]` (one 24-byte region `409A..40B1`). 4DC7 `505F` writes
  `40A6[4..11]=0x10` → `409A[16..23]=0x10` → NPC descriptor `0x10E` (8×8); `2DA8`/`141A`
  rewrite `40AA[0..7]=0x10` through the same alias; `24C2` advances `1732` streams into
  `409A[16+slot]` (live MAP1 slot4 reaches 0x14 → descriptor `0x112`). Tile animation
  `0800:240B`: guard `3988!=0`;
  w5800=(w5800+1)%3; 10 tiles `{57,58,59,5A,5B,69,6A,6B,6F,71}` (DS:4B0 file 0x3A660) each
  3×128B frames stride 0x180 at `0x2892:D582`; **source identity CLOSED:** Reko prints
  segment immediates +0x800 high; raw 0800:320B is `mov dx,0x2892`; ANIMATE.ICN → 049D
  nibble → `207F:0572` in place (len arg words 0x780 → 0xF00 B) → `207F:0A76` 0xF00 B to
  `0x2892:D582`; phase0 via 0A9F on BTTLTECH A400 reproduces 11:55 live A400 **0 diffs**
  in all 4 planes (0x1F40 each). NPC wander `0800:24C2`: 8 slots,
  D399 timer, D398 hi=npc/lo=facing, waypoint tables 4564/4596, movement 191B, stream
  advance 1732 into 409A[16+slot], RNG&0x1F arrival. `2C50` action menu is map-region window1/menu1 (rows7/8),
  not traversal; optional M2.4b.
- **Capture reality:** 11:55 coherent planes reproduce raw chunky `fa1baa06`, map `3622a872`,
  left `a50bcf3d`, AC strip `97f0ee3e`, A400 `65552d71`, AC00 strip==A000 21600/21600.
  `map_mcp.png` is the **same frame** after the resident 2FE8:0 palette attribute fold: its
  6580 differing RGB pixels vs raw planes are palette-only; planes folded → map_mcp 64000/64000
  and mapped FNV full `3c775705` / map `20c3c435` / panel `a50bcf3d`.
  `renders/map_*`/mode13/11:39 sets remain unusable/never pair.
- **Ordered plan:** **M2.3a** `world_panel.c/.h` ports `4CAC/4AA6/4BC1/1FDF` + persistent
  O15 window4, composite left 104px (FNV gates above); **M2.3b** `mechshap_load` 070A
  extraction + `0377` sprite blit + `world_overlay` `2A93`/`051B` (corrected fresh MAP1 diff
  = 32 px of one 8×8 id 0xA6 at (208,96); landed below); **M2.3c** `anim_1732` stream, `240B` tile anim (source
  capture OPEN), `24C2` NPC wander; **M2.4** traversal/passability/deep-water (8×8 blocks
  code 0x0F + DS:4A0/tables), cursor/formation update `191B/17BB/186F`, `[015A]` repeat,
  scroll/wrap, 2DA8/1DA8 refresh, building entry/return; optional `2C50`/direction label.
  **M2.4 landed below (`1dcc5ba`, 51 OK):** exact traversal/passability/deep-water/
  formation/wrap, `[015A]` repeat, trigger-loop split; `2C50` action menu landed M5.3a;
  direction-label print wiring landed 2026-12-27c.
- **OPEN:** marker cull borrow interpretation; 070A extraction/walk frame roles; anim source
  CLOSED (ANIMATE/0572/0A76); `[398E]` descriptor pass; cursor bracket (none
  found); palette DAC; party-marker bounds/`[53D0]:0x30+si` (closed M4.4b1); 400C/403E overlap semantics;
  409A stream sharing across slots; fresh W3a capture.

### M2.3a left EGA panel + O15 window persistence — landed 2026-12-23 (`867ac43`, 48 OK)

- **Code:** new `btech-c/src/world_panel.c/.h`: `WorldPanel` persistent 88×88 window-4
  interior + latch; `world_panel_init`, `world_panel_set_o15_frame` (ANM 0xF20 → 88×88 via
  `anm_frame_pixels`), `world_panel_set_win4_pixels/clear_win4`, `world_panel_draw`
  (`0800:4CAC`), `world_panel_draw_unit` (`0800:4AA6`), `world_panel_draw_bar`
  (`0800:4BC1`), `world_panel_format_credits` (`207F:3BD2` + `1631:1FDF` width-10 pad),
  `world_panel_fill_rect` (`1F3D:01FB`), `world_panel_outline_rect` (`1F3D:031C`),
  `world_panel_pilot_name` (DS:0x1CA 0..10). `loop_world_paint_full` paints map+panel;
  `phase_render` uses it; `--render-world` stages exact 4DC7 vector and includes panel;
  panel reset on world unload. `startup.c` runs panel draw after 4DC7/32B3, syncs O15
  frames, clears window4 after O15 tail; prompt text no longer wiped before O15 (matches
  live `title_key.png`).
- **Exact layout:** window 3 `(1,13,11,11)` frame3, optional 0388 clear, `"BDC"` DS:0x0ACA
  at (9,13) fg15; party loop j=0..7 skip `C614==FF`, max 4 rows rows `0x0E+2i`; pilot name
  col1; bars at cols `*8` for 9/0x0A/0x0B (x 72/80/88), 6×14 outline 0x0E (CGA3), fill
  `y+14-value..y+13` colour 0x0A (CGA1), damage overlay x74..76 colour4; `"C-Bills:"`
  (1,22), green0A width-10 value row23; window4 frame4.
- **FNV-1a 104×200 gates:** `map_mcp` (fresh 35cr) `a50bcf3d` matched; `game5_loaded`
  (Jason/Rex/Russ 57cr) `76b828f9` matched; `title_key` (fresh 20cr + O15 frame3;
  0/7744 differing pixels under fold) `fa254ea7` matched; `walk1` (GAME5 + "South")
  `af82112f` matched after direction-label wiring landed 2026-12-27c.
- **Pins:** corrected map-only pin `DE4150AE`; full map+overlay+panel pin `96CB3402`;
  `--render-world` output equals it (PPM md5 `c0067d44…`); left-panel fresh pin `7DF2D70B`.
  Earlier map+panel-only `C2029B6C` is superseded by the 2026-12-27 exact-map/overlay fix.
  Real Xvfb/SDL:
  prompt+O15+panel matches `title_key`; after O15 MAP1+panel (`C-Bills 35` after allowance
  tick) matches real layout; GAME5 load shows loaded party/credits.
- **HARNESS/OPEN:** periodic panel repaint from state (original event-driven); local
  descriptor table; pilot ids >10; CGA colour branch implemented per ASM not live-tested;
  wounded-unit damage overlay no capture; direction label consumer closed 2026-12-27c
  (remaining open window4 writers beyond O15/direction label unchanged).

### M2.3b MECHSHAP 376 sprites + 0377 blit + 051B/2A93 overlay — landed 2026-12-23 (`160141e`, 49 OK)

- **Code:** new `world_overlay.c/.h`: `mechshap_load(cmp_raw,len)`/`mechshap_load_sheet(sheet,len)`)
  `mechshap_desc(id)`/reset/loaded, `MechshapDesc{rows,cols,data}`;
  `world_overlay_blit(ac00,desc,x,y,row_trim)` exact `207F:0377` EGA plane/bit/clip;
  `world_overlay_marker_add(bs,id,wordA,wordB)` = `183B:27C9`; `world_overlay_markers` = `2A93`;
  `world_overlay_units` = `051B` (2A93 + 3 sprite layers + `[398E]` pass + formation tail);
  `world_overlay_formation` = `191B` tail; `WorldOverlayState{d1f9[8],frame_32b2[8],
  frame_32ae[4],unit_count}`. `render_world_paint_overlay(RenderOverlayFn)` runs overlay
  on AC00 between `18EF` and `06C3` commit; `loop_world_render_init` loads MECHSHAP from
  `original/cmp/MECHSHAP.CMP`; `loop_world_paint_overlay/loop_world_paint_full/phase_render/
  --render-world` use it; overlay runtime reset on unload; panel preserved.
- **Verified geometry:** `070A` args rows,cols,y,x,id; descriptor header +1=rows-1, +2=cols,
  data +4 = rows×cols×4 B (plane-interleaved per column; +0/+3 uninitialised); staging
  `246C:244B` is the **expanded** 320×200 4-plane image after `207F:0572` (not nibble buffer),
  `0931` copies with 0xA0 row pitch. 17 ranges exact contiguous 0x00..0x177 (0x7C-7D 2×14,
  0x7E-7F 1×8, 0x80-81 2×16, 0x92-9D 3×24, 0x176-177 2×11, others 3×24/1×8 per header table).
  MECHSHAP.CMP 16918 B, prefix 0x4214, fmt 0x02; expanded sheet FNV `ADBB8393`; 376/376 ids
  extracted (22736 B payload). Sprite data FNVs: 0x92 A27BCEB3, 0x93 5975933C, 0x94 238852B5,
  0x95 0F5DB4A0, 0x96 62498916, 0x97 9DD87C5E, 0x98 D4A37CB5, 0x99 4D55563D, 0x9A 42F3275B,
  0x9B 4E98E02B, 0x9C B43A780B, 0x9D 0197D600.
- **Fresh MAP1 frame pins (corrected 2026-12-27):** base map-only `DE4150AE`; map+overlay
  **`89554320`**; map+overlay+left panel **`96CB3402`** (CLI PPM md5
  `c0067d448630bb05953802f108af1551`); left panel `7DF2D70B`. Diff base→overlay is exactly
  32 px inside the 8×8 descriptor `0xA6` box at (208,96) from `409E[0]=409A[4]=0x10` +
  `D562[0]=D55E[4]=0x96`; independent reconstruction (base→planes→one 0377 blit 0xA6→commit
  →chunky) equals overlay frame byte-for-byte; deterministic. Earlier fresh sprite id 0 was a
  wrong slot indexing (409A[0]/D55E[0]) and is retracted. Id 0x92 vector also tested.
- **Real play:** Xvfb/SDL title→prompt Yes→O15→MAP1+panel; on-foot party figure visible at
  (208,96) in the city/palace map pixel-identical to the live capture; Down scrolls, Up
  restores map and sprite box to 0 diffs vs pin; credits tick 35→50; prompt/panel intact.
- **Selftest group 49 `selftest_world_overlay`:** 49 OK data/no-data (83 skips no-data).
  In-code 070A geometry/bounds, 0377 plane/bit/clip/row_trim, 27C9 append+wrap, 2A93
  paint/toggle/entry63/borrow cull, formation 191B carry, 051B party/story/fade/D346/D1F9
  gates/position rewrite; data MECHSHAP hashes, fresh diff/reconstruction/determinism/pins,
  CLI map parity.
- **HARNESS/OPEN:** fresh W3a frame differential CLOSED 2026-12-27 (live 11:55 planes +
  `map_mcp.png` fold, 64000/64000); marker cull borrow interpretation; `[398E]` pass
  producer/coords/`[3C42]` treated as descriptor 0x92; `409A` slots beyond
  12-slot BldState model treated 0; CGA `28EB` path; GAME5 marker pin. (D1F9 writer
  closed 2026-12-27f: it is the unified record b9 byte; group 49 gate expectation fixed.)

### M2.3c world animation: 1732 streams + 240B tile animation + 24C2 NPC wander — landed 2026-12-23 (`4e90ba0`, 50 OK)

- **Code:** new `world_anim.c/.h`: `world_anim_stream_init/next`, `WorldAnimState` (1F6
  streams, 396C marker, 409A id, 3920 facing, 42F6, w5800, 57FE), `world_anim_reset`,
  `world_anim_direction_stream`, `world_anim_facing_key`, `world_anim_sync_party`,
  `world_anim_direction_for_key`, `WORLD_ANIM_STREAMS_BYTES`/`WORLD_ANIM_TILES`;
  `world_anim_expand_0572`, `world_anim_source_from_animate`, `world_anim_tile_0a9f`,
  `world_anim_tile_apply`, `world_anim_tile_240b`; `WorldAnimMoveFn`/`WorldAnimRngFn`,
  `world_anim_npc_24c2` (BldState pos_rec/pos_save/pos_4004/4036/tables, cursor
  saved/restored via `battle_coord_step` = 191B). Loop per-spin animation step, arrow
  facing dispatch, ANIMATE source staging, MTP table staging; accessors
  `loop_world_a400_plane`, `loop_world_anim_phase`, `loop_world_anim_spin`.
- **Verified bytes:** `1732` at file 0x4B32; facing table 16×8 B file 0x2B4F0; DS:0x25A
  offsets `0x270+8d` slots 0..3 (and init 0xC..0xF), DS:0x27A `0x2B0+8d` slots 4..0xB; 4DC7
  pointer init `0x270/0x27E8` (not 0x2FE8); direction-label consumer `fn0800_0000`
  `0800:00B3..00E3` printing DS:0x1AA strings (landed 2026-12-27c). DS:0x160 key words verified.
- **Pins:** corrected fresh pins (`DE4150AE` map-only, `89554320` overlay, `96CB3402` full,
  `7DF2D70B` panel) because `240B/24C2` run in `phase_render` not paint. Group 50 checks
  fresh D55E bases (0/0x96/0x92 etc), 240B phase cadence 1→2→0 on real A400, 57FE every-third-
  spin wrap, arrows advance stream/repaint when a story slot staged.
- **Real play:** arrows scroll map (one Left 249156 px changed), title/prompt/panel fine.
  Tile animation not observable on any shipped world map: exhaustive 128×128 cursor scan
  over all 14 MTPs finds no composed prop equals an animated A400 id, though 240B rewrites
  A400 every spin. Walk-frame change needs an active story slot; fresh 4DC7 leaves all story
  byte0=FF, so fresh MAP1 party sprite does not walk-animate (exact behavior).
- **2026-12-27f updates:** `24C2` world step now calls the verified `1631:0006` path step
  ported in `loop.c` (`loop_world_move_0006`, `loop_world_blocker_16ab`) instead of the NULL
  callback; the existing 1DE9 property window is rebuilt (`map_window_rebuild_1314`) and
  synced before each 24C2 call, gate=`w0150`, cost/position tables from the live window.
  `24C2` dx/dy normalization thresholds are signed16 `0xFF80/-128` (X) and `0xF080/-3968` /
  `0x0F80/+3968` (Y), then `+0x1A`/`+0x0C` (old wrong thresholds fixed). `4024/4056` and
  `4014/4046` aliases of unified `4004/4036` are mirrored at new-game, `2DA8`, `104E`,
  combat `141A`, `bld_pos_4024_sync`, and every 24C2/arrival store. The 051B NPC gate is the
  unified `b9` byte (draw only when `b9==0`), not the old inverted presence flag; `D1F9`
  is an alias of that byte, so there is no unmapped D1F9 writer. **2026-12-27i:** 051B relX
  lower bound is the sign-extended imm8 `-0x73` (not `+0x8D`), and `409A[16..23]` aliases
  `40AA`/`40A6[4..11]` (0x10 → descriptor `0x10E`, 24C2 stream id → `0x112`); live
  forced-state render at `(104,96)` and live settled slot4 state (`0C5F/C017`, `409A[20]=0x14`)
  are pinned by `world_npc_visible_v1.json`. C walk/arrival is tested on real MAP1 state
  (`selftest_citadel_talk` group 74); natural full 24C2 walk frame sequence from boot OPEN.
- **HARNESS/OPEN:** 240B/24C2 only on world-render path (original unconditional); 3988 guard passed
  0 (producer OPEN); non-EGA `207F:28A8` CGA/Tandy path not ported; party facing slots 0..3
  gated story byte0!=FF; 0xFF bounded retry;
  4DC7 early D55E-by-story block not ported; 4DC7 initial stream
  pointer segment 0x27E8 raw runtime alias OPEN. Group 50 `selftest_world_anim`: 50 OK
  data/no-data (86 skips no-data). Group 74 `selftest_citadel_talk`: 74 OK covers the four
  Citadel Talk original frames + 24C2 real MAP1 walk/arrival.

### 2026-12-27g map-animation cadence correction

- Original `0800:0000` gates `240B`/`24C2`/render/timer/economy behind idle counter
  `[bp-0x1A]` (`0` init, reload `0x0A` at `l0800_044A`, no-key `1F3D:0006(1)` one
  retrace + `DEC`/`JNS` skip): 11 vertical retraces per active render spin (~157 ms min,
  key immediate). C `loop_run` previously called `phase_render` every 14 ms iteration
  (70 Hz, 11x fast); now mirrors the idle gate via `loop_idle_spin_step` /
  `LOOP_MAINLOOP_IDLE_RELOAD 0x0A` in normal world mode, keeping modal BLD/quiz/prompt/
  menu/mission service at per-retrace cadence. Live Spice86 fresh-MAP1 w5800 capture
  mean 0.1938 s (`fixtures/runtime/world_anim_timing_v1.json`); group 75
  `selftest_world_timing`. See `docs/engine/main-loop.md` for the full rule.

### 2026-12-27i NPC world visibility correction (cull -0x73 + 409A aliases)

- **Root causes:** (1) `0800:0848` `cmp word [bp-0x18], 8Dh` is `83 7E E8 8D`: x86
  sign-extends imm8 `8Dh` to `0xFF8D` = **-0x73**, not `+0x8D`. C's `overlay_window_cull`
  used `+0x8D` and culled every NPC near the cursor (2A93 uses the same bound at
  `0800:2BC5` `83 7E FA 8D`). Upper bound remains `0x00A7` (`81 7E E8 A7 00`), Y
  `0xF080..0x0F98`, borrow flags sum 0. (2) `409A[16..23]` aliases `40AA[0..7]` and
  `40A6[4..11]` in the single 24-byte region `409A..40B1`; C kept `pos_409a`,
  `pos_40a6`, `pos_40aa` as separate arrays. 4DC7/2DA8 therefore left
  `pos_409a[16..23]=0`, giving descriptor `0xFE` instead of the original
  `0x10+0xFE=0x10E`; 24C2's stream id in 409A[16+slot] was also not mirrored to
  `pos_40aa`/`pos_40a6`.
- **Fix:** `overlay_window_cull` lower bound `-0x73`; `bld_pos_409a_aliases()` syncs
  `pos_40a6=pos_409a[12..23]` and `pos_40aa=pos_409a[16..23]` at 4DC7, 2DA8, combat
  `141A`/`bld_return`, and `world_anim_sync_party`; combat `141A`'s `40AA=0x10` now
  correctly overwrites `409A[16..23]` (group 60 mirror expectation corrected for
  slots 16..23).
- **Live evidence (fixture `fixtures/runtime/world_npc_visible_v1.json`, anchor
  `WORLD_NPC_CULL_0800_0848`):** forced Spice86 state (cursor `0C45/C019`, slot16
  `b9=0`, X/Y `0BB8/C019`, `409A[16]=0x10`, `D55E[16]=0xFE`) drew descriptor `0x10E`
  8×8 at `(104,96)`, matching the 8×8 pixel pattern (25 changed map pixels). Natural
  fresh MAP1: C step4 spawns slot4 at `0C45/C014` (`b9=0`, descriptor 0x10E at
  `(208,56)`, frame FNV `A639913F`), walks right until same-page cull at x=0C53
  (step52, `relX=0x28`), settles at `0C5F/C017` (step88, `409A[20]=0x14` → id 0x112),
  matching live Spice86 memory (`4004[20]=0C5F/C017`, `409A[20]=0x14`, record4
  `b8=0x12,b9=0`). `world_visual_parity_v1` fresh/right/right_pgdn frames were
  captured in that settled state; group 72 pre-rolls 90 phase_render spins and group
  70 runs 88 steps before comparing. Live `world_visual_parity` all 9 frames remain
  64000/64000.

### M2.4 world traversal: passability, deep water, formation, scroll/wrap — landed 2026-12-23 (`1dcc5ba`, 51 OK)

- **Code:** `world.c/.h`: `world_passable(prop,gate)` (strict `prop < gate`), `world_tile_prop`,
  `world_cursor_tile_x/y`, `world_deep_mask/slot/water` + `WORLD_DEEP_WATER_MESSAGE`,
  `world_step_prop_index`, `world_step_blocked`, `world_formation_delta` (file `0x3DBC6`),
  `world_direction_label` (`DS:0x160` → `DS:0x1AA` `"\rNorth"`..`"\rNorthwest"`, segment
  `0x36DB`), `world_check_building_trigger_exact` (party loop), `WORLD_GATE_DEFAULT 0x55`.
  `map_window.c/.h`: `map_window_prop`, `map_window_cursor_word_step`, `map_window_cursor_step`
  (exact `207F:158C/163B/16E3/17C5`: Y stepped before X; X page high byte ±1 clamp `0`/`0xF`;
  Y page high nibble ±0x10 clamp `0`/`0xF0`; page change flat-shifts 3×3 grid, rebuilds 3
  cells, re-derives `1886` shadow, writes `2DA8` queue; `mw_18d8`, `104E` refactored onto it).
  `loop.c/.h`: exact traversal (`world_traverse_exact`), `[015A]` repeat
  (`loop_world_repeat_key`, `LOOP_WORLD_STEP_DEEP_WATER`), `loop_world_set_cursor/gate/repeat`,
  `loop_world_deep_latched/message/segment_mut`.
- **Verified ASM findings/corrections:** passability `1631:0006` `cmp ax,[0150]; jc pass` and
  `1C12` `cmp [bp-10],ax; jge blocked` → `prop < gate`. **Party trigger loop**
  (`400C/403E/4072`, 1DCA..1E63) compares X **exact** and Y exact; the X±1 window is only the
  **story/NPC** loop (`4004/4036/406A`, 201D..20CF). Order differs: party runs trigger → gate;
  story runs gate → trigger (blocked story step can still prompt). Property index identity:
  `x=form_dx+dx+0x1A`, `y=form_dy+dy+0x0C`, row `((y&~1)>>1)*0x18` from `DS:0x48C`, col
  `sar(x-0xD,1)`, parity `+1/+0x18`, added to `[09ED]` lands the cursor window cell for even
  cursor words. Deep water mask only on 8-tile edges (`X&0xF==0xF/0`, Y `0xF/0`), `DS:0x4A0`
  `{0,5,3,0,7,8,6,0,1,2…}` slot, `1DE9:7A4+slot == 0x0F` from `13D9` `grid1|grid2` (not
  per-tile property). `191B` masks `0xF7F/0x80/0xF07F/0xF80`; formation tables `0x464/0x47C`
  (party), `0x45C/0x474` (story), slot0 `(0,0)` so unit0 == cursor. Repeat `[015A]` default 1
  iterations of `218F+051B`, breaks only on `D55C` latch (prompt/deep), not property block;
  `00EC` clears `D55C` after the key.
- **Pins:** corrected fresh pins (`DE4150AE` map-only, `89554320` overlay, `96CB3402` full,
  `7DF2D70B` panel). Group 51 checks fresh map paint, 5U Citadel, corrected-map route + Right
  Training Center prompt, south-edge Y wrap, v2 fixture window, GAME5 save cursor,
  deep-water captured table at `0x034F/0xC044`, repeat/D55C.
- **Real play (Xvfb/SDL):** `--new-game` 5×Up → Citadel prompt (`Return` opens Citadel menu).
  With the corrected city map the old straight 23×Left+89×Down line blocks at tile prop 0x79
  (cursor 0C2E/C027); the verified in-map BFS route (len 167) reaches 0C2D/C072 and one Right
  tentatively hits slot 0 `(23,57)` → `"Will you enter the / Training Center?"` (`Return` starts
  the quiz). Default title → MAP1 same. One Right moved 22,359 map px, left panel 0 px identical,
  idle 0 px. Deep water not reachable on fresh MAP1 (no `0x0F` block code anywhere on MAP1;
  only GAME5-era coastal grids have it).
- **M5.3d landed (`d92a227`):** Show Overhead Map `0800:3D40`/`3FAE` implemented with
  visibility[2048] mapped in save, 3×5 strips/3×3 cells, 24×40 fog pass, hint, cursor RNG,
  exit 3×3 `2DA8`/`1DA8` refresh; see M5.3d entry in `WIP.md`/`viewport.md` correction above.
- **M5.3c landed (`4a01e8d`):** Inspect Character `0800:378D` and detail `0DAB:1AFE` renderer
  implemented (BTSTATS load-once background, fields/bars/armament/actuators, single-pass
  steady colours; palette cycling/heat blink timing OPEN); Allocate `0800:4D57` wired;
  Show Overhead Map `3D40`/`3FAE` later wired M5.3d `d92a227` (see above).
- **HARNESS/OPEN:** `2DA8` full body landed M4.4b1 `743530c` in parallel exact 1DE9 model
  (`2DA8` cell ramp/codes/MAP/ICN/host/drive-select); legacy paint page retains inverted
  staging and `1DA8`/`18EF/06C3` paint stays on existing path; direction-label print landed
  2026-12-27c; `2C50` action menu later wired M5.3a `b467e49` (Save/Load menus; other rows stub);
  per-scene `t0150` writes from `135D` not
  wired (accessor only); exact-mode prompt uses deferred Yes/No model; `[D55C]` transient
  deep latch separate from `WorldTrigger` prompt latch; interactive GAME5 load not re-run in
  this slice (covered by group 45). Group 51 `selftest_world_traverse`: 51 OK data/no-data
  (43 skips no-data).

### M4.4b1 full `0800:2DA8` refresh — landed 2026-12-26 (`743530c`, 69 OK)

- Exact 1DE9 model (0x3000) in `loop.c/.h`: `loop_world_exact_prepare/reset/segment_mut`,
  `loop_world_invoke_2da8`, `loop_world_refresh_after_load`; `bld.h/.c` full `fn0800_2DA8` body
  with `Bld2da8Host` (`read_mtp`, `icn_load`, `grid_ramp`, `drive_select`), `bld_invoke_0800_
  2da8_host`, `bld_invoke_0800_4621`; `BldState` alt X/Y tables + map2da8/drive_select/ICN
  counters/audit. Closed `[53D0]:0x30+si` cell table: static `2965:0030`/EXE 0x2B2B0 sparse
  256B (nonzero 0x28,4B,62,66,7D,8A,A6,B9,C2,CC,D5).
- MTP layout: 5 header, 0x80 NPC names, 0x100 building names, 4×0x20 tables (X/Y/altX/altY),
  0x10 slot map, 0x08 tail8, 0x1000 raw tiles at +0x21D; ramp 0x90++ into DS:170[cell] at
  `(header[2]<<3)+header[1]`, rows=height>>3, cols=width>>3, stride 8. MTP read always runs;
  only trailing `28CC(2)` conditional on n==1||n==0xB||signed n>=0xE; `28CC` is DOS
  drive-select INT21h AH=0Eh. GAME5 MAP5.MTP 32×32 cursor 0x0215/0xC035 -> codes
  `98 99 9a 9c 9d 9e 3e 3e 3c`; ev028 codes `9d 9e 9f 3e 3c 26 3f 39 27` = cursor 0x0220/
  0xC041 (block 2,4); exact 4DC7 order fresh MAP1 codes `93 94 95 9b 9c 9d a3 a4 a5`; the
  legacy paint staging was corrected to this exact order on 2026-12-27 (pins refreshed).
- 32B3/startup load refresh uses full 2DA8 on mirror preserving M5.3a save/RNG pins (HARNESS/OPEN:
  original would advance shared RNG/rewrite D390; ledger 8 draws recorded); EGA 00D1 path
  counted; missing-file retry headless; non-EGA OPEN. GAME5 saved-cursor MAP5 promotion via
  the 2DA8 host landed 2026-12-27 (71 OK; see page-transition section below).
  Real SDL: fresh overhead/Inspect; GAME5 menu/startup load Allocate refusal natural without
  gdb. Group 69 `selftest_bld_2da8_full` 69 OK.


### Fresh-start visual correction — landed 2026-12-27 (70 OK)

- **User-visible defects fixed:** fresh `--new-game` / title→O15→MAP1 showed a Locust (descriptor
  0) in green wilderness instead of Jason on foot in the city/palace. Two root causes, both decoded:
  1. `0800:051B:068F` party layer reads `es:[i+409E]` (`409A[4+i]`) and `es:[i+D562]`
     (`D55E[4+i]`). The C overlay used `409A[i]`/`D55E[i]`: fresh `409A[0]=D55E[0]=0` drew
     descriptor 0; correct `409A[4]=0x10` + `D55E[4]=0x96` draws `0xA6` (8×8 on-foot figure).
  2. `0800:4DC7` order is `104E(w)` → `2DA8(4,1)` ramp → `1DA8/1886` → `1314`; the legacy paint
     staged the ramp before `104E`, so `0BFB` regenerated cell 4 from B0B and wiped the ramp.
     Fixed `world_stage_render_segment` order; cursor block-window changes now run the exact
     `32B3/3D40` refresh (`world_refresh_block_window`: 104E, static-cell-table `2DA8` per
     nonzero cell via `world_stage_mtp_cell`, 1886); `ov_exit` mirrors 2DA8 onto the paint
     segment; `loop_world_set_cursor` syncs `BldState` formation.
- **Palette presentation fix:** the original keeps the `2FE8:0` EGA attribute map resident
  (1→0, 5→9, 9→1, …). SDL now installs that map for direct `--new-game`/`--world` and no longer
  resets to identity after startup; raw PPM dumps remain canonical palette-index dumps.
- **Live evidence:** `/mnt/data/opencode/viewport-live/map_plane0..3.bin` (11:55 planes) and
  `map_mcp.png` are one frame; folding the planes through `2FE8:0` equals `map_mcp` 64000/64000.
  `--new-game --frames 4` produces raw chunky `0xFA1BAA06` (map region `0x3622A872`, left
  `0xA50BCF3D`), matching the 11:55 planes 64000/64000, and mapped full `0x3C775705`
  (map `0x20C3C435`, panel `0xA50BCF3D`), matching `map_mcp.png` 64000/64000. Static fresh pins:
  map-only `DE4150AE`, overlay `89554320`, full `96CB3402`, panel `7DF2D70B`; `--render-world`
  PPM md5 `c0067d448630bb05953802f108af1551`, full FNV `96CB3402`.
- **Corrected-map consequences:** the old straight 23L+89D route to Training is blocked by
  prop `0x79` at tile `(23,20)`; selftests now use the verified BFS route (167 steps, ends
  0C2D/C072) + Right. M3.2a live-world forced encounter (`v60 C`) still spawns active mask
  `00A40000`, 91 draws, 6 rejections, but 28DB's 30-step scan no longer engages on the city map
  (rounds/shots 0; old 12/39 was inverted-map). M3.3a/3b real-map battle view pin is now
  `CC4C1847` (was for the corrupted map).
- **Tests/real play:** new group 70 `selftest_fresh_start` (70 OK data+no-data) pins slots,
  descriptor 0xA6 8×8, exact block codes `93 94 95 9B 9C 9D A3 A4 A5`, frame hashes, palette
  map, and the live 4-step raw/mapped golden hashes. Real Xvfb/SDL: `--new-game` scale 3/2
  matches `map_mcp` visually (left panel 0 diff; 44 px animation-phase diff at capture);
  default no-arg INFOCOM→title→MUSIC_WAIT→prompt Enter→O15→MAP1 reached phase DONE (250 frames,
  music 1/1) with on-foot Jason in the city; 5×Up Citadel prompt works.
- **Follow-up landed 2026-12-27 (71 OK):** normal movement page changes drain the 0800:218F
  queue into full `2DA8` (MTP read/tables/grid ramp/8 shared-RNG stock draws), `world_map_apply_raw`
  keeps the runtime `WorldMap` trigger/name/tile view in sync, exact 1DE9 codes sync from the
  paint segment, and GAME5 save refresh promotes WorldMap to MAP5. Remaining: direct harness
  `world_stage_mtp_cell`/paint-only jumps stay render-only; animation phase varies per instant;
  building prompt/entry scene clip cleared 2026-12-27e below (window7 prompt/O17 original-frame parity).

### World page-transition runtime table refresh — landed 2026-12-27 (71 OK)

- **Movement queue:** `world_traverse_exact` follows the exact `0800:218F` order with new
  `map_window_scroll_step` axis calls: vertical scroll (if dy) → drain the 3-entry queue
  (`9F3` cell index / `9F6` static-table index → `OV_CELL_TABLE` map number →
  `bld_invoke_0800_2da8_host` full `2DA8` + `map_window_1886`, queue slot → FF; clears stale
  00/FF slots even without a scroll) → horizontal scroll (if dx) → drain again → `1314/1DF8`.
  The runtime `2DA8` uses a temporary BldLink whose RNG callback is the shared game roller
  (`rng_draw()`), so stock rows advance the exact 8 global draws. The exact 1DE9 model page is
  mirrored from the paint segment (0x272..0xAFA) after every moved step's 1314 update, and
  `s_world_paint_w` tracks the processed cursor block so the next paint does not redo `104E`.
- **Runtime table sync:** `loop_2da8_grid_ramp` copies raw tiles + ramp into both the exact
  model page and paint page and calls new `world_map_apply_raw(&s_world_map, raw, len)`
  (header/names/X/Y/alt/slotmap/tail8/raw+decoded tiles, growing tile buffers when needed),
  matching `2DA8`'s single-memory-image table copies for triggers, building names and prompts.
  `loop_world_refresh_after_load` and `ov_exit` share the host, so GAME5's saved cursor
  (`w=C2`, `MAP5.MTP`) and overhead exits now update `WorldMap` too; GAME5 paint no longer
  stays MAP1.
- **Evidence/tests:** synthetic `world_map_apply_raw` MAP1→MAP5→MAP1 + truncated reject; real
  movement `0x0400/0xC000` (w=C4) Left → `0x037F/0xC000` (w=C3) queues table `C2` map 5 into
  cell 3: `WorldMap` 32×32/1024 tiles/slot0=5/`Mechit-Lube`/`0x022C,0xC008`, BldState tables
  MAP5, `map2da8_calls=1/rng_draws=8/file=MAP5.MTP/last_map=5/last_cell=3`, RNG advanced exactly
  8 draws, exact block codes == paint codes, paint preserves MAP5; empty window `CC→CD` does
  no 2DA8/RNG and keeps MAP1; GAME5 `refresh_after_load` promotes MAP5. Diagonal down+right
  `0x0B7F/0x607F → 0x0C00/0x7000` exercises the split drain (vertical `w=0x7B` → `0x8A` MAP2
  cell6 + 8 draws, horizontal `w=0x7C` → `0x7D` MAP3 cell5 + 8 draws): `calls=2/rng_draws=16/
  last_map=3/last_cell=5/file=MAP3.MTP`, final `WorldMap` MAP3 tables/tiles (`0x0D36,0x7038`,
  same `slot0=5`), shared RNG +16 draws, exact codes == paint. New group 71
  `selftest_world_page_tables`, **71 OK data+no-data** (no skipped data checks; walk1 now green).
- **OPEN:** direct harness cursor jumps/paint-only `world_stage_mtp_cell` refresh remain
  render-only (no 2DA8 tables/RNG); other-map save acceptance remains M5.1/full-save matrix.

### Direction-label consumer + 8-way normalized world movement — landed 2026-12-27c (71 OK)

- **Key dispatch:** `world_dispatch_key` now normalizes the input through
  `text_key_normalize(text_key_canonical(key))` and maps the eight DS:0x160 words
  (`0xFFB8/FFB7/FFB3/FFAF/FFB0/FFB1/FFB5/FFB9` = N/NE/E/SE/S/SW/W/NW) to `(dx,dy,dir)`,
  including PgUp/Home/End/PgDn diagonals and 0D1D W/A/S/D/numpad aliases; calls
  `world_facing_key(dir)` then `loop_world_repeat_key(dx,dy)` (exact) or `loop_world_step`
  (legacy).  `types.h` adds `KEY_END/KEY_PGUP/KEY_HOME` (PGDN already 0xAF) and SDL maps
  PageUp/Home/End.
- **Label print:** if the transient latch is clear (`!s_world_deep_latch &&
  s_world_trig.latch_d55c == 0` and not BLD/prompt), the matching `world_direction_label`
  string (`"\rNorth"`..`"\rNorthwest"`) is printed into persistent window 4
  `(1,1,11x11)` at fg 0x0F via new `world_panel_print_direction` (0800:00B3..00E3 ->
  1E56:03F5).  `WorldPanel` gains persistent `win4_cx/win4_cy` cursor state and the 88x88
  window-4 buffer is updated with the exact CR newline / end-flush / 07CB 8-px scroll
  behavior; `world_panel_clear_win4` resets the cursor (0388).
- **Evidence/tests:** `walk1` GAME5 panel + `"South"` now matches **AF82112F** (was the only
  remaining file-dependent selftest SKIP); in-code checks cover CR+word row placement,
  cursor advance (South (5,1), next East (4,2)), 12-label scroll wrap cursor (9,10),
  clear reset, NULL guards; group 71 checks real C4→C3 movement prints `"West"`
  (`win4_cx=4,cy=1`) and diagonal `KEY_PGDN` 0xB7F/0x607F→0xC00/0x7000 prints `"Southeast"`
  (`win4_cx=9,cy=1`) while draining MAP2→MAP3.  Real Xvfb/SDL `--new-game` with xdotool
  `Right` at ~0.6 s (`--frames 90`) leaves panel-other pixels unchanged and paints 85
  white-on-black pixels in window4 around (8,16) (baseline window4 all black); map region
  scrolls.  **71 OK data + no-data**, no data SKIP remaining; gates green (make/CMake 0
  warnings, ASan/UBSan/LSan, combat_diff 209/209, ai_diff OK, full_loop strict 0/10,
  ledger 0/4, live_shots 141/141, fixture/BLD tools).

### Emulated-original world visual parity — verified 2026-12-27d (72 OK)

- **Method:** live Spice86 run of `original/exe/UNBTECH.exe` (same binary fixture
  `e2900776…`) booted EGA adapter 3 / hard disk C:, title key Enter, first-time prompt
  Enter -> O15 -> fresh MAP1 main loop. With the guest paused, for plane p=0..3:
  write GC index 4 (`0x3CE`), write GC4=p (`0x3CF`), read 64K at `0xA0000`; reconstruct the
  320x200 4-bit EGA-index frame (40 B/row, MSB left, bit p from plane p). **No palette
  mapping/fold is involved**; raw indexed frames compare byte-for-byte against C `g_fb`.
- **Captured states and results:**
  - **fresh** (cursor `0C45/C019`, credits 35, 3 `240B` animation phases): C fnv values
    `A10B8F3E`, `628AA36B`, `FA1BAA06` match all three emulated phases **64000/64000**
    (0 differing pixels); phase0 is the earlier 11:55 capture `FA1BAA06`/panel `A50BCF3D`.
  - **right** (one Right arrow: cursor `0C46/C019`, credits 50, window4 `"East"` label):
    emulated/C 3 phases `B1849540`, `58D7BA32`, `FAA3BBCB` — all **64000/64000**.
  - **right_pgdn** (Right then PgDn diagonal: cursor `0C47/C01A`, window4 stacked
    `"East"`/`"Southeast"`): emulated/C 3 phases `B604A143`, `14BDD7B0`, `0888B2C1` —
    all **64000/64000**.
- **Automated gate:** new group 72 `selftest_world_visual_parity` reproduces the three
  scenarios through `loop_new_game`/`loop_world_render_init`/`loop_dispatch_key`/
  `phase_render` and checks all 9 full-frame FNV hashes plus cursor/window4 cursor
  (`0,0` / `4,1` / `9,2`) and credits; **72 OK data+no-data** (maps/font skipped in
  no-data). Fixture `fixtures/runtime/world_visual_parity_v1.json` (required; manifest
  entry `world_visual_parity_v1`, all 9 FNV/MD5/SHA-256 hashes + exact capture recipe);
  local frames and side-by-side PNGs under `/mnt/data/opencode/world-visual-verify/`
  (`fresh_side_by_side.png`, `right_side_by_side.png`, `right_pgdn_side_by_side.png`)
  are byte-identical originals/C copies. 0 pixel differences across all 9 frames; gates:
  make/CMake 0 warnings, ASan/UBSan/LSan, all Python diffs/fixture tools green.

### BLD entry scene clip + Citadel/Request-Katrina original-frame parity — landed 2026-12-27e (73 OK)

- **Root cause of missing left panel picture:** `0FDC:008E..00AC` gates on
  `DS:0x141A[bld_index]` and calls `0800:48B7(scene,1)` before the BLD script. For Citadel
  (BLD index 1) the byte is 17 → `O17.ANM` frame 0, drawn at window 4 `(8,8)` over the
  retained world panel. C previously skipped the entry clip, and the world prompt used
  window 0/full-screen clear (`render_clear(0)`), wiping the entire panel before entry.
  `135D:0004` was also mislabeled as the general building interior; it is the endgame
  `ENTRANCE` arg-0x14/D342 room reveal only (see above).
- **Fix:** `loop.c` adds `s_bld_scene_anm[26]` (`DS:0x141A` anchor), `world_entry_scene()`
  (one raw `207F:0BC0` draw, `anm_play_gate(scene,1,draw,mask)`, `anm_load_index`/
  `anm_stream_next`/`anm_play_frames`, `world_panel_set_o15_frame` to store pixels and
  `anm_draw_frame` at `(8,8)`), public `loop_world_bld_scene_index`/`loop_world_scene_plays`/
  `loop_world_scene_last`; called from `loop_world_enter_name()` after staging the BLD.
  `world_prompt_begin()` now performs `1CD3:17C6` exactly (select window 7, clear, frame 0)
  before printing the prompt; `loop_world_prompt_answer()` no longer full-screen-clears.
  Outer epilogue clear now also clears persistent `WorldPanel.win4` (`world_panel_clear_win4`)
  to erase the scene clip before `4CAC(1)`.
- **Fixture/evidence:** live Spice86 captured 4-plane EGA-index frames for fresh→5 Up→Enter
  Citadel (`citadel_entry`: full 64000 B FNV `F7B1CBB7`, md5 `169a875d…`, SHA-256 `7d944e14…`)
  and Enter on menu 8 selection 0 Request Katrina (`request_katrina`: FNV `93D5B540`, md5
  `d544c566…`, SHA-256 `702c3b70…`), plus O17 crop 88×88 at `(8,8)` FNV `AF24C68A` (SHA-256
  `19574b44…`). C reproduces both full 320×200 frames **byte-identical 64000/64000** (0 pixels
  differ); world panel left of window 4 and O17 panel bytes match exactly. New required
  fixture `fixtures/runtime/citadel_scene_visual_v1.json` (manifest `citadel_scene_visual_v1`);
  local original/C frames under `/mnt/data/opencode/citadel-visual-verify/`.
- **Test:** group 73 `selftest_citadel_scene` checks the 26-byte table (and EXE bytes when
  present), O17 panel/screen crops, exactly one entry RNG draw, Citadel entry FNV `F7B1CBB7`
  and Request-Katrina FNV `93D5B540`, and wait-hold blocking. **73 OK data+no-data**; all 72
  prior groups, 26 BLD pins, combat corpus/AI/full-loop/ledger gates green. HARNESS: entry
  clip 50-retrace pre-delay and per-frame waits collapsed to final shown frame; BLD direct
  `loop_enter_bld_name/slot` CLI harness does not route the world-entry scene call.
