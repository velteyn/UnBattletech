# Engine: Input & Navigation (runtime, observed)

> How to actually drive the original in the emulator: movement keys, building entry, and the
> trigger-spot quirk. Observed live 2026-09-28. Combat is documented in
> [`../combat-system.md`](../combat-system.md) (§22 encounter flow).

## Movement = ARROW KEYS
Despite the old docs' WASD/`QWEA...` tables, the game moves with the **arrow keys**:
`Up 0x48, Down 0x50, Left 0x4B, Right 0x4D`. The handler `fn0800_218F` compares the returned key
against **negated** scancodes (`0xB8`, `0xB0`, `0xB5`, `0xB3` = −0x48/−0x50/−0x4B/−0x4D), i.e. the
BIOS getkey wrapper returns negative scancodes for extended keys. Home/End/PgUp/PgDn are handled too.

The **arrow keys are primary**. Correction 2026-12-17: `1E56:0D1D` also normalizes letter/numpad
aliases to the same navigation codes — `W/w/8` Up, `X/x/2/`` ` `` Down, `A/a/4` Left, `D/d/6/0x0C`
Right, `Q/q/7/\` Home, `Z/z/1` End, `E/e/9` PgUp, `C/c/3` PgDn (`S` is not mapped). The old
"WASD was not used" note was true only for the raw arrow scan; the normalizer accepts them.
C `world_dispatch_key` (2026-12-27c) applies canonical+0D1D normalization and dispatches all
eight DS:0x160 directions (arrows + Home/End/PgUp/PgDn diagonals); when the D55C latch is clear
it prints the matching DS:0x1AA label (`"\rNorth"`..`"\rNorthwest"`) into window 4 at fg 0x0F
via the 1E56:03F5 path (`world_panel_print_direction`, persistent window4 cursor/88x88 buffer).
In the MCP harness use `bt.py`'s `up/down/left/right`.

## Building entry = stepped unit-vs-table match (decoded 2026-12-13)

Walking onto a building's **entrance tile** triggers a popup:
`Will you enter the <building>?  Yes No` (Yes highlighted by default). Confirming enters the interior (loads that BLD).
- Example (start map, Pacifica Training School): stepping onto ~`(34,10)` → `Will you enter the
  Citadel? Yes/No` → interior: *"You are standing in the House Steiner citadel, the center of Lyran
  Commonwealth operations on Pacifica. Will you: Request to see Katrina / Visit Hall of Legends /
  Enroll in combat class / Talk to others / Leave the citadel."*
- Example (GAME5 city): unit-formation alignment onto slot4 `(17,27)` → `Will you enter the
  Hospital?` → interior with heal/seminar/records/talk/kit/leave menu.
- Movement is blocked by building walls except at these entrance gaps.
- Mechanism (reko `0800:1C12`, live-verified; **exact loop split verified M2.4 `1dcc5ba`**):
  each movement step into a walkable tile runs two trigger loops: the **party** loop
  (`400C/403E/4072`, 1DCA..1E63) compares party-unit positions against the building tables
  `0x4564/0x4596` with **X exact and Y exact** (then checks passability); the **story/NPC**
  loop (`4004/4036/406A`, 201D..20CF, `0x406A` gate) uses **X ±1 / Y exact** and checks the
  gate before the trigger (a blocked story step can still prompt). First slot 0..0xB match
  latches `D55C`. Formation tables (file `0x3DBC6`; party X/Y `0x464/0x47C`, story `0x45C/0x474`)
  have slot0 `(0,0)`, so **unit0 == cursor** (`191B` masks `0xF7F/0x80/0xF07F/0xF80`); the old
  "unit0 = cursor+(0,−2)" note was wrong. Full recipe in
  [`formats/map-bld-triggers.md`](formats/map-bld-triggers.md).

## Trigger-spot quirk
An entrance tile stays "armed": after leaving a building, **walk DOWN (south)** to step off the
trigger, otherwise moving sideways/up re-fires the same `Will you enter ...?` popup.

## Start-map entrances (navigation)

Building entrances are just trigger tiles (§above). Live-verified on the start map:
**Citadel ≈ `(34,10)`**; **ComStar ≈ `(51,10)`** (road **east along y=12** to the end, then **north**
between the two red wings). The **barracks is to your far left**; southeast of the barracks is the Mech
training-center entrance. Other buildings: Weapons, Armor, Lounge, Mechit-Lube.

> The building/POI layout and entrance coordinates are **world-map content** — canonical list in
> [`../world-map.md`](../world-map.md) §3; the ComStar interior flow is in
> [`../story/story-system.md`](../story/story-system.md).

## Cursor system (`tA44B` / `tA44D`)

*(moved from `story/story-system.md` §17.12)*

- **`0x1DE9:0xA44B`** (render data segment): cursor X. Low byte = pixel column (0–39 in 8px
  character units), high byte = sub-pixel / grid flags.
- **`0x1DE9:0xA44D`**: cursor Y. Same format. (The old `0x569E:+0x131` location was wrong:
  `[0x569E]` holds `0x2A0F`, not a cursor struct.)
- **Cursor reset on window select**: `1E56:0388` zeroes text cursor `[56E2]:3748`/`[56E4]:374E`;
  **`fn1E56_021D` does not exist** (0x021D is inside `01E7` shape stamper).
- **Coordinate packing** (used in combat targeting): X = `(val & 0xF00) >> 1 | (val & 0x7F)`,
  Y = `(val & 0xF000) >> 5 | (val & 0x7F)`; masks `0xF7F`/`0xF07F` for grid/sub-pixel precision.
- **Step/wrap (`207F:158C/163B/16E3/17C5`, M2.4):** low byte `0..0x7F`; X page in high byte
  (`±1`, clamp `0`/`0xF`), Y page in high nibble (`±0x10`, clamp `0`/`0xF0`); Y is stepped
  before X; on page change the 3×3 grid window flat-shifts, 3 cells rebuild, shadow `1886`
  re-derives and the `2DA8`/`1DA8` refresh queue is written. `1631:0006` passability is strict
  `prop < t0150`.

## Keyboard / menu input (`fn1F3D_0259` + `207F:0B8A`)

*(moved from `story/story-system.md` §17.12; corrected 2026-12-17)*

`207F:0B8A` issues BIOS INT 16h and returns extended keys as negated `-AH`
(Up `0xFFB8`, Down `0xFFB0`, Left `0xFFB5`, Right `0xFFB3`; Home `0xFFB9`, End `0xFFB1`,
PgUp `0xFFB7`, PgDn `0xFFAF`). `1F3D:0259` either reads `0B8A` directly (and stores into the
ring at `[56F6]:0xA0` / index `[56F4]:39F8`) or returns queued bytes when `[56F0]:3938 != 0`;
it remaps `0x68` ('h') → `0x48` ('H'), treats **`0x48` as ASCII 'H'** (re-read or wait 0x1E
retrace ticks — NOT the Up arrow), waits 1 tick via `1F3D:0006` for other keys, and calls
`207F:3BDC` (kbhit/console status, INT 21h AH=0Bh). It does **not** invoke movement handlers.
`1E56:0D1D` normalizes keys (see alias list above) and `0800:218F` dispatches movement.

| Normalized key | Code | Handler effect |
|----------------|------|----------------|
| Up/Home/PgUp | `0xFFB8/FFB9/FFB7` | `fn207F_158C()` etc — cursor up/world scroll |
| Down/End/PgDn | `0xFFB0/FFB1/FFAF` | `fn207F_163B()` etc — cursor down/world scroll |
| Left | `0xFFB5` | `fn207F_16E3()` — cursor left |
| Right | `0xFFB3` | `fn207F_17C5()` — cursor right |
| Space | `0x20` | `fn0800_2C50()` — action/select menu |
| Enter | `0x0D` | Confirms selection |

The arrow-key handler (`fn0800_218F`) loops 3 times over world tile entries at offset `0x09F3`,
refreshing units via `fn0800_2DA8()` (encounter-unit refresh/setup) and rendering tiles
beneath the cursor via `fn207F_1DA8()`. Per-step repeat count is `[015A]` (default 1) and
breaks only when `[D55C]` is latched by a prompt/deep-water block, not on a property-blocked
step; `00EC` clears `[D55C]` after the key (M2.4 `1dcc5ba`).

**Verified traversal mechanics (M2.4, `1dcc5ba`):** passability (`1631:0006`) is strict
`tile_prop < t0150` (same `> tile_prop` direction as §world-map §7a); gate `0x55` from `2DA8`,
`0x8B`/`0x21` from `135D`. Blocked steps do not move cursor/units and do not run the trigger.
Cursor words `0xA44B/0xA44D` step through `207F:158C/163B/16E3/17C5`: low byte `0..0x7F`, X page
in high byte (`±1`, clamp `0`/`0xF`), Y page in high nibble (`±0x10`, clamp `0`/`0xF0`), Y stepped
before X; on page change the 3×3 window flat-shifts, rebuilds 3 cells, re-derives the `1886`
shadow and queues a `2DA8` update. Deep-water check `0800:1C12` (world-map §7b): block-edge-only
mask → `DS:0x4A0` slot → `ES:0x7A4` 9-byte 8×8-block neighbourhood `OR`; neighbour `0x0F` sets
`D55C=1` and prints `DS:0x410`.

## Data notes
- World/local map cursor: `0x1DE9:0xA44B` (X) / `0xA44D` (Y); tile = `(raw>>1)&0x7F`.
- `fn0800_218F` = arrow-key movement; building entry is tile-triggered (not key-triggered).

## SPACE menu (`fn0800_2C50`) + settings (`fn0800_3BD0`) — closed 2026-11-04 (E2)

SPACE opens `fn0800_2C50`, dispatching `1E56:0B5E` menu results. The on-screen menu (verified visually 2026-11-05, 8 rows with party) is: 0 Return to game (exit), 1 Change game settings → `3BD0`, 2 Allocate men in 'Mechs → `4D57` (body unread, slot-inferred), 3 Inspect Character → `378D` (roster/status incl. Mapper Yes/No line and traitor tell), 4 Heal Characters → `1431:000A(0)` (field heal, free), 5 Load Game → `32B3` (shows "Load Game:\rOne..." at `DS:0x5C7`), 6 Save Game → `35D3` (shows "Save Game:\rOne..." at `DS:0x673`; save-fail + map-room-refusal), 7 Show Overhead Map → `3D40` (map strips + unit overview). **Corrects the old E2 mapping** (2 as tech, 4 as enter-building, 5 as stock, 6 as stats, 7 as special): ComStar stock buy runs through `fn1CD3` case `0x07` (COMSTAR `F5 07` → 1-cr/unit bulk buy; sell is `F5 08`, display `F5 06` — NOT a mode). Without party members the menu shrinks to 7 rows (Allocate row dropped).

> **RESOLVED 2026-12-17 (static + live): party gate INSERTS Allocate (7→8 rows); Load is always present.**
> The old 2026-12-14 note ("both variants show 7 rows; swaps Allocate↔Load") was wrong.
> `fn0800_2C50` starts with window-1 descriptor `[53E4]:12=0x0D`, `:16=7` and menu-1 row count
> `[53E6]:A6=7`; if any story slot 0–3 has `[0x2A0F:0xC724+i*0x7D] != 0xFF`, it increments
> `[53E6]:A6` to 8, decrements window top `[53E4]:12` to 0x0C and increments window height
> `[53E4]:16` to 8. Live: `[53E4]=[53E6]=[56DE]=0x29D8`; fresh menu descriptors `0D/07/07`;
> after setting `0x2A0F:0xC724=0x00` in RAM (slot 0 occupied) the menu showed **8 rows**:
> Return / Change / **Allocate** / Inspect / Heal / **Load** / Save / Show, descriptors
> `0C/08/08` (artifact `/mnt/data/opencode/viewport-live/live_party_menu.png`; fresh 7-row
> `live_s2.png`). `0x051F` is four string chunks: `0x051F` 2 rows (Return/Change), `0x0543`
> Allocate (printed only when party flag set), `0x055B` 4 rows (Inspect/Heal/Load/Save),
> `0x0592` Show. So fresh (no party) = 7 rows (Load at result 4); party = 8 rows (Load at
> result 5, Allocate at 2). **Re-rig recipe:** fresh boot → adapter 3 → drive 3 → spaces →
> SPACE → Load → Five → GAME5 map (57cr, Jason/Rex/Russ). `1E56:0B5E(1)` only draws/handles
> the highlight bar (menu record at `[56DE]:0x90+id*0x10`: +2 y-offset, +4 highlight width,
> +6 row count, +8 selection, +0xC colour; Up `0xFFB8`/Down `0xFFB0` wrap; confirm 0x0D/0x20;
> ESC 0x1B is ignored — the ESC restore branch is unreachable). See Viewport doc
> "Window/menu UI engine" for full 1E56 details.

`fn0800_3BD0` prints `DS:0x896` (settings list) with a dynamic sound line (`"Turn Sound
O"` + `"ff"` if `[0x15C]≠0` else `"n"` → Off/On), plus `DS:0x8CE` (outtakes/quit/cancel),
then menu `0x21`:
- 0 → movement-rate submenu (`0x8F9`: One/Two/Four steps) → `[0x15A]` = 1/2/4 (skips 3;
  the main-loop repeat count at `0800:009A`; reset to 1 on init).
- 1 → combat-speed submenu (`0x92F`: Fastest…Slowest/Keypress) → `[0x15E]` = 0–5,
  then `0800:4CAC(1)`. Effect: gated delays — `1543:0C50`, `1631:1A27`, `1631:1DCC`
  (`0xC·[0x15E]` ticks via `1F3D:0006`, instant `1F3D:0259` when `==5`/Keypress).
  Tick-unit semantics OPEN.
- 2 → `XOR [0x15C],1` (sound on/off — gates the `0000:30BF` PC-speaker cue player,
  §28.1). Verified display + toggle; audible effect is WONT_DO with sound.
- 3 → outtake submenu (`0x95D`) → `D35B` = result, then `4CAC(1)`. Effect:
  `0800:33FE` copies `D35B→menu 0x26 record +8` (`[53E6]:0x2F8`); `0800:48B7` takes
  the outtake path when `(raw_draw & mask) == 0`, with `DS:0xAC4` words `0x0003`,
  `0x000F`, `0x003F` (M5.3b correction; old "bit `D35B·2`/probabilities OPEN" wording
  imprecise). `D35B` is `BldState.state[0x4F]`, inside the 256-byte state block.
- 4 → quit confirm (`0x993`, `0x9CF`, `1A13(0)` → `[0x152]`).
- Else → exit (`3D3F`).

### M5.3a SPACE/Save/Load menu implementation (2026-12-25, `b467e49`, 65 OK)

- `0800:2C50` action menu now wired in `loop.c` (fresh 7 rows / party 8 with Allocate inserted
  row 2; window1 top/height 13/12; menu1 rows 7/8; frame id 1; cursor (17,6)/(17,7)).
- `0800:32B3` Load menu exact window3/DS:05C7/menu 0x28/bar/slot path and live `saveload_apply`;
  `0800:35D3` Save menu decoded/implemented (gate `D34E==state[0x42]`, refusal window7 DS:6D2,
  normal window3 DS:0673, no overwrite confirmation, success silent, failure DS:6AD fg4), with
  `saveload_save_slot`/`world_write_file` writing version `0x0C` + body + cursor preserving
  unknown bytes. Persistent shared menu selection across reopen is faithful.
- Verification/Open list: `docs/formats/memory-map.md` M5.3a; group 65
  `selftest_save_load_menus` (65 OK data/no-data).

### M5.3b Settings menu + field heal implementation (2026-12-25, `a8111a3`, 66 OK)

- **Settings `0800:3BD0`** uses the current window 1 from `2C50` (no `0281`/`0004`):
  fresh `(14,13,25×7)` / party `(14,12,25×8)`, clear + `03F5` text. Exact strings/menus:
  main `DS:0x896` + `DS:0x8C9 "ff"` / `DS:0x8CC "n"` + `DS:0x8CE`; menu `0x21` yoff0
  width25 rows6 col0x0E, cursor end `(6,5)`. Movement `DS:0x8F9`, menu `0x27` yoff1 rows3,
  selection `[015A]-1` (extra `--` when 4), restored yoff0, cursor `(10,3)`, results 0/1/2
  -> `[015A] 1/2/4`, `D34E` (`state[0x42]`) forces 1. Speed `DS:0x92F`, menu `0x22` yoff0
  width25 rows6 col0x0E, cursor `(8,5)`, `[015E]` result 0..5, boot default 2, calls
  `0800:4CAC(1)`. Outtake `DS:0x95D`, menu `0x26` yoff1 width25 rows3 col0x0E, cursor
  `(12,3)`, stores `[015A]/[015E]/D35B`, calls `4CAC(1)`. Quit `DS:0x993` then `DS:0x9CF`
  on same cursor, wrapped rows 13–17 incl. `Yes No`, `1A13(0)` default No; Y/y/Left=Yes,
  N/n/Right=No, Enter/Space confirm; ESC/other redraw; writes `[0152]=answer (1/0)`.
- **Heal `0800:2D72`:** only pushes 0, calls `1431:000A(0)`, then `2D9F` calls `1F3D:06C3`
  border repaint; same free helper as BLD case 0x18, no `1631:1FDF`. Public
  `bld_hospital_free(BldState*)` wraps existing `1431:000A(0)`: D335 cooldown window7/messages
  + delay + keywait; doctor scan max signed C61E (+0xA); nested `0x17` wounded scan; treatment
  window; 1D6 rolls only RNG; C623=min(C623+mult*sum,10*C615); D335=0x3F. `4CAC(1)` routed via
  `loop_world_panel_draw(...,1)`, `4CAC(0)` via heal event sink. HARNESS: 50-retrace delay
  counted, key wait any-key dismiss; D335/4CAC(0) execute before UI dismiss (original keywait
  precedes them; final state same, timing collapsed).
- At M5.3b Allocate `4D57`, Inspect `378D`, Show Overhead Map `3D40` remained
  close-clean `action_unsupported`; Allocate/Inspect landed M5.3c `4a01e8d`; Show Overhead
  Map `3D40` landed M5.3d `d92a227` (no SPACE action rows remain unsupported).

### M5.3c Allocate + Inspect Character implementation (2026-12-25, `4a01e8d`, 67 OK)

- **Allocate `0800:4D57`:** exact 9-byte gate `ES:[0x7A4 + 0..8] & 0x80` with `ES=[53C8]` =
  1DE9 render segment (Reko `~0x079A` is display of `cmp ...,9h`, no 0x79A range). Live GAME5
  table at `/mnt/data/opencode/live-capture4/ev028_03AB_map.bin` offset `0x7A4`:
  `9d 9e 9f 3e 3c 26 3f 39 27`; **M4.4b1 correction:** that capture is cursor
  `0x0220/0xC041` (block 2,4), not GAME5 save cursor `0x0215/0xC035`, whose exact codes are
  `98 99 9a 9c 9d 9e 3e 3e 3c` (bit7 set → refusal). Pass tail: `1467:0002(0)` → `4CAC(1)` →
  `0388` clear window4. Fail: `1CD3:17C6` window7 clear/frame0 + `DS:0xACE`
  `"It would be dangerous to dismount so close to a populated area."` + `1F3D:086A` delay +
  `1F3D:0259` key wait. New `loop_world_block_codes[_set]` accessors; `BldState.heat[8]`
  runtime mirror of `[5458]:slot+0x6E` (not in save body); public
  `bld_assign_1467_0002(BldState*,u16)` and `bld_party_menu_candidates()`.
- **Inspect Character `0800:378D`:** window6 (14,1,25×23) clear/frame0; prompt `DS:0x6FF`
  wrapped rows 1–3, `Yes No` row 4; character labels `DS:0x772/0x7A3` green `0x0A` (CGA 1),
  `2867` fields fg `0x0F`; pilot/health line at (0,4) overwrites `Health:` label with
  `<pilot><health phrase>` as designed. Armor paragraph row 8 uses `4DDB[type]−C622`;
  traitor tell `D333 && D331==slot` uses `DS:0x7FF` at (0,8) fg 0x0E, sets `[53EC]:374A=1`,
  and skips armor paragraph. Toggle rows: MedKit `(8,21)=D450`, Mapper
  `(20,21)=D33D(state[0x31])`, Field Surgery Kit `(19,22)=D451`. Mech roster uses
  `1CD3:0D` rows `D31A+1`; extra row reads `list[sel]` initialized zero → slot 0.
- **Detail `0DAB:1AFE`:** header `DS:0x127E`, name/tons fg 0x0E, pilot fg 0x02, rider fg 0x03
  / `Unknown` / `None`, 3 skill bars, armament bar `C74A + count(==0x22)`, armament rows
  (weapon name index `v-1`, loc bands LA..H, dim `0x08` for bit7), actuators (low nibble legs,
  high nibble arms vs `+0x69/+0x6A`), 11 armor/aux bars via `DS:131C/1332/1306`, heat bar clamp
  0..30. `378D` zeroes selected story slot heat before detail (so real Inspect detail enters
  heat 0). `BTSTATS.CMP` load-once background via `render_icn_load` + `scene_unpack`. Menu
  kinds `LOOP_MENU_INSPECT_PROMPT/MECH/CHAR/CHAR_DETAIL/MECH_DETAIL`,
  `LOOP_MENU_MSG_ALLOCATE_DANGER`, accessors `loop_menu_inspect_detail/character`.
- **Tests:** group 67 `selftest_action_allocate_inspect`, 67 OK data/no-data; all 66 prior
  groups/26 BLD/fresh/HUD pins/BLD case 0x18/M5.3a/b checks green. **HARNESS/OPEN:**
  `1467:0002` interactive assignment loop remains delegated `BLD_UI_1467_0002` (only verified
  state/UI-request part runs); `0DAB:1AFE` multi-pass palette cycling (16-pass
  `1F3D:0525`/`134C`/`1360`) and heat-bar blink timer OPEN; delays counted not timed; out-of-range
  signed story/unit/roster indices and `arg>=12` detail fields guarded; real-play load does not
  yet refresh 1DE9 `0x7A4` block table before SPACE (gate staging via setter/gdb; selftest
  checks exact gate).

### M5.3d Show Overhead Map (`0800:3D40`/`3FAE`) — 2026-12-25 (`d92a227`, 68 OK)

- Wires final action row to `LOOP_MENU_OVERHEAD`: `[014C]=1`, cursor save/arrows/SPACE exit
  (`D346!=0 || D310==0` forced non-SPACE exit), optional D346 branch, deterministic `3FAE`
  screen (3 bands×5 strips, 3×3 cell blocks, 24×40 fog pass, center `MAP<n>.MTP` load,
  `<0x90` TINYLAND / `>=0x90` MAP chunk, bottom hint `09F7`/`0A16`, 2×2 blinking cursor with
  one raw RNG draw iff cursor on-screen), exit 3×3 `2DA8`/`1DA8` refresh only when `D346==0`,
  `1314/18EF/051B/06C3/4CAC(1)/0388/014C=0`; visibility[2048] mapped in save.
- Tests/Open: `docs/formats/memory-map.md` M5.3d; group 68 `selftest_action_overhead_map`.

### M4.4b1 full `0800:2DA8` refresh — 2026-12-26 (`743530c`, 69 OK)

- `bld.c/.h` full `0800:2DA8` body (`Bld2da8Host`, `bld_invoke_0800_2da8_host`,
  `bld_invoke_0800_4621`) + loop parallel exact 1DE9 model (`loop_world_exact_*`,
  `loop_world_invoke_2da8`, `loop_world_refresh_after_load`); `loop_world_block_codes` exact
  `1DE9:7A4..7AC`. 32B3 menu/startup load refresh now fills exact codes (GAME5 refusal natural
  without gdb/setter); 3D40 exit/4D57 gate use exact model. MTP read always runs; only trailing
  `28CC(2)` conditional on n==1||n==0xB||signed n>=0xE; `28CC` = DOS drive-select INT21h AH=0Eh.
  Cell table static `2965:0030`/EXE 0x2B2B0. Details/Open in `formats/memory-map.md` M4.4b1.
