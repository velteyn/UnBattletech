# Memory Map: BattleTech - The Crescent Hawk's Inception

> **Scope (2026-09-28).** This file is the **address / memory map only**: segment & offset tables,
> struct layouts, and pointer/function tables. **Behaviour, narrative, file formats and rendering are
> NOT here** — they live in their canonical docs (see [`../INDEX.md`](../INDEX.md)). Sections that used
> to carry behavioural content were replaced with pointers to the canonical doc.

## MZ EXE Physical Segment Layout

The locally unpacked working copy `UNBTECH.EXE` (derived from the shipped packed original `BTECH.EXE`; not an original artifact — see `docs/SOURCES.md`) has **3 physical segments** in the MZ relocation table:

| Segment | Relocs | Contents | Reko Sub-Segments |
|---------|--------|----------|-------------------|
| `0x0000` | 1608 | Main code + some data | 0800, 0D27, 0DAB, 0FDC, 11B8, 135D, 1431, 1467, 1543, 1631, 183B, 1AE8, 1CD3, 1E56, 1F3D, 1FC5, 204B, 207F, 246C, 2FE8, 3EDB |
| `0x1000` | 830 | Combat code segment | (combat system, Spice86 segment 1000) |
| `0x3000` | 854 | Primary data segment | Tile props, BLD filenames, game state |

**Runtime data segments (empirical, 2026-09-28)**: at runtime the game switches segments; with the
standard Spice86 load base (`0x17D`) the observed values are: `0x1DE9` = world-map/render data
(cursor `0xA44B`, tiles `0x0F00`), **`0x2A0F` = game state** (state array `0xD30C`, credits `0xD370`,
story `0xC724` / unit `0xC614` slots, flags `0xD450`), `0x3858` = UI/viewport struct (+ stack).
This is why "DS:0x..." entries below may actually live in the game-state segment. See
`docs/UNVERIFIED_DISCOVERIES.md` §6.

**EXE Entry Point**: `0x187F:0x2D82` (file entry; earlier CONTEXT.md wrote Reko pseudo-label `19EF:2D82`). Runtime load base is `0x017D` (link segment + `0x17D`); `runtime_phys = file - 0x1C30` (`file = runtime_phys + 0x1C30`). The old "difference `0x170` is the load base" note was wrong.

## Spice86 Runtime Segment Mapping

Spice86 observes these runtime segments (relocation-adjusted):

| Spice86 ID | Segment | Content |
|------------|---------|---------|
| cs1 | `0x0000` | PSP + low memory vectors |
| cs2 | `0x0170` | Early init code |
| cs3 | `0x0697` | Init/loading code |
| cs4 | `0x071B` | Init code |
| cs5 | `0x094C` | BLD loader/interpreter (0FDC in Reko) |
| cs6 | `0x0DD7` | Utility functions |
| cs7 | `0x0FA1` | Combat/interaction code |
| cs8 | `0x1000` | Combat system (core) |
| cs9 | `0x1643` | Combat support (1CD3 in Reko) |
| cs10 | `0x17C6` | Text renderer (1E56 in Reko) |
| cs11 | `0x18AD` | Border/UI (1F3D in Reko) |
| cs12 | `0x1935` | Graphics rendering (207F in Reko) |
| cs13 | `0x19BB` | Interrupt handlers / sound |
| cs14 | `0x19EF` | Combat subroutines |
| cs15 | `0x2000` | Combat/weapon data tables |
| cs16 | `0x24D7` | Tile/animation code (246C in Reko) |
| cs17 | `0xC000` | BIOS/VGA ROM |
| cs18 | `0xF000` | BIOS ROM |
| cs19 | `0xF100` | VGA ROM |

## Data Segment (0x3000 / runtime segment) Memory Layout

All offsets are relative to the data segment base (`DS` register, typically segment 0x3000 at runtime, reachable via the relocation table).

> **Reading DS-relative tables from the file (2026-09-29):** the anchor is `DS:0x2ED8` (weapon table) =
> `UNBTECH.exe` file offset `0x3D088`. So **`file offset = DS_offset + 0x3A1B0`** — use this to dump any
> `DS:xxxx` table above straight from the binary (e.g. `DS:0x141A` → file `0x3B5CA`). Note the Reko
> **code** addresses in the generated `.cs` are `+0x1700` from the file's physical layout
> (`r2 phys = Reko linear − 0x1700`).

> **Runtime values (verified live via the emulator MCP, 2026-09-29):** load/relocation segment
> **`L = 0x017D`**; main data segment **`DS = 0x3858`** (so `DS:0 =` file `0x3A1B0`, matching the anchor).
> Cross-checks: `DS:0x2ED8` → physical `0x3B458` = `"Cudgel"`; the TRAINING line `"Other cadets…"` at
> physical `0x399B4` = `DS:0x1434`. Stored code/far-call segments relocate by **`+L`** at runtime (e.g.
> stored `0x187F` → runtime `0x19FC`, the BIOS `int 16h` wait wrapper). Read memory via the Spice86 MCP
> (`bt_read_memory`) or HTTP `GET :20000/api/memory/{addr}/range/{len}`; the physical↔file map is
> `physical = L*0x10 + (file − 0x3400)`.

### 1. SYSTEM VARIABLES (Offset 0x0000-0x03FF)

| Offset | Size | Name | Description |
|--------|------|------|-------------|
| `0x0046C` | 2 | `g_t046C` | Global struct |
| `0x0046E` | 2 | `g_w046E` | Global word |
| `0x0062` | 2 | `t0062` | General purpose word |
| `0x006A` | 2 | `w006A` | General purpose word |
| `0x006C` | 2 | `t006C` | General purpose word |
| `0x009C` | 2 | `t009C` | General purpose word |
| `0x014A` | 2 | `w014A` | Main-loop world-render gate (nonzero = run Phase 5 `1314/18EF/051B/06C3`; zero = skip map render and run BLD/text phase; live map=`1`). Not a suspend flag; old value-2 semantics unverified |
| `0x014E` | 2 | `t014E` | General purpose |
| `0x0150` | 2 | `t0150` | Skill gate threshold for LoS blocking |
| `0x0152` | 2 | `w0152` | Exit flag (while `w0152==0`, main loop runs) |
| `0x0168` | 2 | `w0168` | Alternative price for case 0x09 hospital |
| `0x0178` | 2 | `t0178` | General purpose |
| `0x0198` | 2 | `t0198` | General purpose |
| `0x01A8` | 2 | `t01A8` | General purpose |
| `0x01B8` | 2 | `t01B8` | General purpose |
| `0x01F6` | 2 | `w01F6` | Cursor/position word |
| `0x01F8` | 2 | `t01F8` | Cursor/position word |
| `0x0202` | 2 | `t0202` | General purpose |
| `0x0206` | 2 | `t0206` | General purpose |
| `0x0208` | 2 | `t0208` | General purpose |
| `0x022E` | 2 | `t022E` | Timer counter 1 |
| `0x0230` | 2 | `t0230` | Timer counter 2 |
| `0x0232` | 2 | `t0232` | Timer counter 3 |
| `0x0234` | 2 | `t0234` | Timer counter 4 |
| `0x0256` | 2 | `t0256` | General purpose word |
| `0x0258` | 2 | `t0258` | General purpose word |
| `0x026E` | 2 | `t026E` | Graphics mode byte |
| `0x0270` | 2 | `t0270` | Graphics mode byte |
| `0x0272` | 2 | `t0272` | Screen dimension byte |
| `0x0273` | 2 | `t0273` | Screen dimension byte |
| `0x0279` | 2 | `t0279` | Screen dimension byte |
| `0x027A` | 2 | `t027A` | Screen dimension byte |
| `0x027B` | 2 | `t027B` | Screen dimension byte |
| `0x027C` | 2 | `t027C` | Screen dimension byte |
| `0x02A2` | 2 | `t02A2` | General purpose |
| `0x02C9` | 2 | `t02C9` | Screen dimension byte |
| `0x02CA` | 2 | `t02CA` | Screen dimension byte |
| `0x0338` | 2 | `w0338` | Main loop control word (compared to 0x00) |
| `0x09F3` | ? | `t09F3` | World tile entry offset (used in arrow key handler) |

### 2. GAME STATE (Offset 0x0D00-0x0DFF)

| Offset | Size | Name | Description |
|--------|------|------|-------------|
| `0x0D30C` | 256 | `aD30C[256]` | **Generic state array** — modified by BLD opcodes F1/F4, checked by F7/F3 |
| `0x0D30E` | 2 | `tD30E` | State array sub-field |
| `0x0D310` | 1 | `bD310` | **Invasion flag (`D30C[4]`)** — only writer mission grading `0FDC:0629` (`r2 0x8ABE`) sets 1 when `[3772]` armed; gates world encounter roll + allowance/economy; pristine 0 → no random encounters until invasion (old "world map active" label wrong; M3.1 `5ff15cd`); `bD311`=5 |
| `0x0D314` | 1 | `bD314` | **Shop selection index** (0-2, current selected item slot) |
| `0x0D315` | 1 | `bD315` | Shop state byte |
| `0x0D316` | 1 | `bD316` | Alternative price flag (hospital: `!=0` uses `w0168`) |
| `0x0D317` | 1 | `bD317` | Event dispatch state |
| `0x0D318` | 2 | `bD318` | Event dispatch index (case 0x0B checks for 6 or 9) |
| `0x0D31A` | 2 | `tD31A` | State action parameter / jump target offset |
| `0x0D31B` | 1 | `bD31B` | State action parameter byte |
| `0x0D31C` | 2 | `tD31C` | State action parameter |
| `0x0D325` | 1 | `bD325` | State byte |
| `0x0D326` | 1 | `bD326` | State byte |
| `0x0D32F` | 1 | `bD32F` | State byte |
| `0x0D330` | 1 | `bD330` | **Encounter probability mask** — `0x1F`=1/32, `0x7F`=1/128 frames (0x1F while traitor aboard) |
| `0x0D331` | 1 | `bD331` | **Traitor pilot slot** (recruit slot index; GAME5 `0x02`) |
| `0x0D332` | 1 | `bD332` | **Traitor armed** (write-only, 1 = aboard) |
| `0x0D333` | 1 | `bD333` | **Traitor latched** (1 = aboard; cleared post-combat `183B:0Cxx`) |
| `0x0374A` | 2 | `w374A` | **Traitor event armed** (1 = sabotage/resolution eligible; cleared at load `017D:354D`, set `0DAB_18E8`/`0728:19xx`/`1467` assign paths) |
| `0x0D334` | 1 | `bD334` | Encounter timer / state |
| `0x0D335` | 1 | `bD335` | **Cooldown/timer byte** — decremented at `0800:0224` but **not tested** by the encounter gate (M3.1 `5ff15cd`); hospital/cross-call timer role elsewhere |
| `0x0D343` | 1 | `bD343` | Compound movement timer 1 |
| `0x0D344` | 1 | `bD344` | Compound movement timer 2 |
| `0x0D345` | 1 | `bD345` | Compound movement timer 3 (citadel attack trigger) |
| `0x0D346` | 1 | `bD346` | **Star map / alternate view flag** |
| `0x0D370` | 4 | `dwD370` | **C-Bills** (32-bit: `tD370` low word, `tD372` high word) |
| `0x0D374` | N*4 | `aD374[]` | **Per-item-type player quantity array** (uint32 stride 4) |
| `0x0D376` | N*2 | `aD376[]` | **Per-item-type player data array** (uint16 stride 2) |
| `0x0D390` | ? | `tD390` | Inventory/unit data |
| `0x0D392` | ? | `tD392` | Inventory/unit data |
| `0x0D394` | ? | `tD394` | Inventory/unit data |
| `0x0D396` | ? | `tD396` | Inventory/unit data |
| `0x0D398` | ? | `tD398` | Inventory/unit data |
| `0x0D399` | ? | `tD399` | Inventory/unit data |
| `0x0D450` | 1 | `bD450` | **Training complete flag** |
| `0x0D451` | 1 | `bD451` | **Milestone marker flag** |
| `0x0D452` | 1 | `bD452` | State byte |
| `0x0D456` | 1 | `bD456` | State byte |
| `0x0D55E` | 24 | `aD55E[24]` | **Per-slot sprite context base** (24 bytes; story slots use D55E[i], party layer 051B uses D562[i]=D55E[4+i] combined with 409A[4+i]; NPC layer 051B uses D55E[16+slot] (0xFE) + 409A[16+slot] (0x10/stream id); fresh 4DC7: D55E[4]=0x96, D55E[0x10..0x17]=0xFE, random fill D55E[0..3]/[0xC..0xF]=0/0x92) |
| `0x0D56C` | 1 | `bD56C` | State byte |
| `0x0D56D` | 1 | `tD56D` | State byte |

### 3. UNIT / COMBAT STATE (Offset 0x4000-0x41FF)

| Offset | Size | Name | Description |
|--------|------|------|-------------|
| `0x4000` | ? | `t4000` | Combat parameter |
| `0x4004` | 48 | `a4004[24]` | **Unit X positions array** (ID * 2 offset → word). Unified 24-word array: entries `8..15` alias `4014`, `16..23` alias `4024`; NPC world slots are `0x10..0x17` and 24C2 current X. |
| `0x4020` | 2 | `t4020` | Unit position field |
| `0x4022` | 2 | `t4022` | Unit position field |
| `0x4024` | 16 | `a4024[8]` | `4004[0x10..0x17]` alias (saved-position X view; mirrors every 24C2/2DA8/104E/new-game store) |
| `0x4034` | 2 | `t4034` | Unit position field |
| `0x4036` | 48 | `a4036[24]` | **Unit Y positions array** (ID * 2 offset → word). Entries `8..15` alias `4046`, `16..23` alias `4056`. |
| `0x403E` | ? | `t403E` | Unit data |
| `0x4052` | 2 | `t4052` | Unit state field |
| `0x4054` | 2 | `t4054` | Unit state field |
| `0x4056` | 16 | `a4056[8]` | `4036[0x10..0x17]` alias (saved-position Y view) |
| `0x4066` | 2 | `w4066` | Unit position / target field |
| `0x4068` | 2 | `t4068` | Unit position field |
| `0x406A` | 48 | `a406A[24]` | **Unit status array** (0=dead/inactive, ID * 2 offset → word) |
| `0x4086` | 2 | `w4086` | Unit word |
| `0x4088` | 2 | `t4088` | Unit word |
| `0x409A` | 24 | `a409A[24]` | **Per-slot display/animation byte**; 409E = 409A+4 is the party base read by 0800:051B:068F together with D562=D55E+4 (fresh: 409A[4]=0x10 + D55E[4]=0x96 = descriptor 0xA6, 8×8 on-foot). **Aliases:** `409A[12..23] == 40A6[0..11]` (`0x40A6`), `409A[16..23] == 40AA[0..7]` (`0x40AA`). 4DC7 sets 409A[0..3]=0, 409A[4..11]=0x10, 409A[12..15]=0, 409A[16..23]=0x10 (via 40A6[4..11]); 2DA8/141A write 40AA=0x10 → 409A[16..23]=0x10; 24C2 stream ids update 409A[16+slot] (live slot4 0x14) and mirror 40AA/40A6. 051B NPC descriptor = 409A[16+slot]+D55E[16+slot] (D55E=0xFE → 0x10E fresh, 0x112 after stream id 0x14); cull lower relX bound is sign-extended imm8 `-0x73` (`0800:0848` `83 7E E8 8D`) |
| `0x40A8` | 1 | `b40A8` | Combat byte |
| `0x40A9` | 1 | `t40A9` | Combat byte |
| `0x40B4` | 576 | `PathSteps[24×24]` | **Per-unit movement path-step array** (24 slot rows × 24 bytes, row stride 0x18; each row = twelve signed `(dx,dy)` pairs; `0x02`=empty sentinel; init 0x02 in `183B:000A`, NOT fog) |
| `0x41D4` | (part of above) | `PathSteps+0x120` | Slots 12–23 of the same 0x40B4 array (not a second grid) |

### 4. UNIT / STORY DATA (Offset 0xC600-0xC7FF)

| Offset | Size | Name | Description |
|--------|------|------|-------------|
| `0xC614` | 16×17 | `aC614[16]` | Unit/pilot records, stride `0x11` (storage 16 `C614..C723`; active BLD loops use 8; see §12; infantry format under §`Infantry Character Format`) |
| `0xC618` | 6 | `aC618[3]` | **Shop item slots** (3 item type numbers currently displayed) |
| `0xC61F` | 1 | `bC61F` | Selection index |
| `0xC620` | ? | `tC620` | Unit/story interaction data |
| `0xC623` | 1 | `bC623` | Unit data byte |
| `0xC724` | 8*125 | `aC724[8]` | **Story state array** of `Eq_107947` (125 bytes each, stride 0x7D; storage 8 `C724..CB0B`; active BLD party loops use 4) |
| `0xC79B` | 1 | `b0057` | **Story state byte** within Eq_107947 struct (0=Training, 1=Citadel Attack, 2=Post-Attack) |
| `0xC79D` | 1 | `tC79D` | Story state byte |
| `0xC79F` | 1 | `tC79F` | Story state byte |

### 5. CURSOR / NAVIGATION (Offsets 0xA44B-0xA451)

| Offset | Size | Name | Description |
|--------|------|------|-------------|
| `0xA44B` | 2 | `wA44B` | **Cursor X / Unit X coordinate** |
| `0xA44D` | 2 | `wA44D` | **Cursor Y / Unit Y coordinate** |
| `0xA44F` | 1 | `bA44F` | Cursor sub-pixel byte |
| `0xA450` | 1 | `bA450` | Cursor sub-pixel byte |
| `0xA451` | 1 | `bA451` | Cursor sub-pixel byte |

### 6. UI / SCREEN STATE (Offset 0x3700-0x3A00)

| Offset | Size | Name | Description |
|--------|------|------|-------------|
| `0x3748` | 2 | `t3748` | Text cursor X (`2A0F:3748`; set by BLD F0, updated by 03F5/07CB) |
| `0x374E` | 2 | `t374E` | Text cursor Y (`2A0F:374E`; set by BLD F0, updated by 03F5/07CB) |
| `0x3776` | 2 | `t3776` | Screen data word |
| `0x377E` | 2 | `t377E` | Screen data word |
| `0x37FE` | 2 | `w37FE` | **Primary text colour word** (live `0x2A0F:37FE=0x000F`; passed with `0x377E` as colour args to `00D5`→`2127`; 0x0F=normal white, 0x0E=highlight, etc.) — not a text-mode flag |
| `0x392E` | 2 | `t392E` | Screen data |
| `0x392F` | 2 | `t392F` | Screen data |
| `0x3938` | 2 | `t3938` | Segment pointer / screen data |
| `0x393A` | 2 | `t393A` | Screen data |
| `0x397A` | 2 | `t397A` | Screen data |
| `0x397B` | 2 | `t397B` | Screen data |
| `0x3984` | 2 | `t3984` | Screen data |
| `0x3986` | 2 | `t3986` | Screen data |
| `0x398A` | 2 | `t398A` | Screen data |
| `0x398C` | 2 | `t398C` | Screen data |
| `0x3990` | 2 | `t3990` | Screen data |
| `0x39A0` | 2 | `t39A0` | Screen data |
| `0x39A2` | 2 | `t39A2` | Screen data |
| `0x39A4` | 2 | `t39A4` | Screen data |
| `0x39F4` | 2 | `t39F4` | Screen data |
| `0x39F6` | 2 | `t39F6` | Screen data |
| `0x39F8` | 2 | `t39F8` | Screen data |
| `0x3988` | 2 | `w3988` | **Tile/location graphics load state** (live map `0x2A0F:3988=0`): nonzero suppresses tile-animation page swap (`0800:240B`); values 1 (map tile-page setup `0800:2E9D`), 2 (`135D:013D` after `0260` expands location page to `A400`), 3 (`135D:06DE` room data load), 0xFFFF; `051B` tests 1/2 for transition repaint |
| `0x398E` | 2 | `w398E` | World map mech render flag |

### 7. SEGMENT POINTERS & FUNCTION TABLES (Offset 0x4F00-0x5722)

| Offset | Size | Name | Description |
|--------|------|------|-------------|
| `0x4FBA` | 2 | `w4FBA` | **Boot adapter index** (0=CGA, 1=Tandy, 2=EGA/VGA, 3=MCGA) — write-only at boot, never a screen mode |
| `0x4FBC` | 2 | `w4FBC` | Transition flag 0/1; **only two reads**, both in `1F3D:049D` after `cmp w4FBA,0/jnz`: effective **only on CGA/64K-EGA (`w4FBA==0`)**, where it selects `0163` decode width `0x04` vs `0x50` and optional `01D7`; inert on w4FBA 1/2/3 (live EGA w4FBC=1 still 104-px panel). Not a viewport/layout switch — see [`../engine/viewport.md`](../engine/viewport.md) |
| `0x4FBE` | 2 | `t4FBE` | Unknown adjacent word |
| `0x4FB8` | 2 | `t4FB8` | UI word |
| `0x52D6` | ! | `t52D6` | Weapon/data pointer |
| `0x52E5` | ! | `t52E5` | Weapon/data pointer |
| `0x52F1` | ! | `t52F1` | Weapon/data pointer |
| `0x52F3` | ! | `t52F3` | Weapon/data pointer |
| `0x52F7` | ! | `t52F7` | Weapon/data table |
| `0x52F9` | ! | `t52F9` | Weapon/data pointer |
| `0x52FC` | ! | `t52FC` | Weapon/data pointer |
| `0x5280` | ! | `t5280` | Weapon/data table pointer |
| `0x5284` | ! | `t5284` | Weapon/data table pointer |
| `0x5300` | ! | `a5300[5]` | Data array |
| `0x532C` | 2 | `t532C` | Weapon/data pointer |
| `0x532E` | 2 | `t532E` | Weapon/data pointer |
| `0x5334` | ! | `t5334` | Weapon/data pointer |
| `0x5350` | ! | `t5350` | Weapon/data pointer |
| `0x5352` | ! | `t5352` | Weapon/data pointer |
| `0x5356` | ! | `t5356` | Weapon/data pointer |
| `0x535A` | ! | `t535A` | Weapon/data pointer |
| `0x535C` | ! | `t535C` | Weapon/data pointer |
| `0x535E` | ! | `t535E` | Weapon/data table |
| `0x5360` | ! | `t5360` | Weapon/data pointer |
| `0x5364` | ! | `t5364` | Weapon/data pointer |
| `0x5378` | ! | `t5378` | Weapon/data pointer |
| `0x537A` | ! | `t537A` | Weapon/data pointer |
| `0x538A` | 2 | `ptr538A` | **Game-state segment selector** (live `0x2A0F`; contains marker arrays D457/D497/D4D7/D517 at +0xD…, visibility CB0C, etc.) |
| `0x53C2` | 2 | `ptr53C2` | **ANM decode workspace segment** (`+0x64`/`+0x66` = ANM source far pointer) |
| `0x53C4` | 2 | `ptr53C4` | ANM player state (`+0xE48A` = frame-loop stop flag) |
| `0x53C6` | 2 | `ptr53C6` | **Pointer to world map tile buffer segment** (resolves dynamically); also read as `+0x42C3` ANM stop flag |
| `0x53FE` | 2 | `ptr53FE` | **ANM filename buffer segment** (seg `0xA800`; `+0x12` = `'O'`) |
| `0x5436` | 2 | `t5436` | Segment pointer for mech tables |
| `0x545C` | 2 | `t545C` | Scene handler segment (`0xD316`, `0xD33E`, `0xD31A`, `0x2EE8`…) |
| `0x545E` | 2 | `t545E` | Scene handler segment (`+0x4584`) |
| `0x5462` | 2 | `t5462` | Scene/cutscene segment (`+0x3938`) |
| `0x5460` | 2 | `t5460` | Segment pointer for BLD translation table |
| `0x5588` | 2 | `t5588` | Segment pointer for tile properties |
| `0x558A` | 2 | `t558A` | Segment pointer for skill gate threshold |
| `0x5590` | 2 | `t5590` | Segment pointer for Y positions |
| `0x5592` | 2 | `t5592` | Segment pointer for X positions |
| `0x55C0` | 2 | `t55C0` | → **sprite table** read by the MECHSHAP blit `1000:1983(id,x,y)` (`+0x39FA` + id*4) |
| `0x55D8` | 2 | `t55D8` | Segment pointer for per-unit path-step rows (24 slots ×24 B at 0x40B4; NOT fog) |
| `0x55DC` | 2 | `t55DC` | Segment pointer for per-unit order queues (`0x32C6`, 24 slots ×0x30) |
| `0x5636` | 2 | `t5636` | Data segment pointer |
| `0x5638` | 2 | `t5638` | Data segment pointer |
| `0x5642` | 2 | `t5642` | Data segment pointer |
| `0x569E` | 2 | `t569E` | Selector word holding the **game-state segment** (`0x2A0F` live). Not a data segment itself; `w4FBA` is at `0x3858:0x4FBA` |
| `0x56A2` | 2 | `ptr56A2` | Data pointer |
| `0x56A4` | 2 | `t56A4` | Data pointer |
| `0x56A6` | 2 | `t56A6` | Data pointer |
| `0x56A8` | 2 | `t56A8` | Data pointer |
| `0x56AA` | 2 | `t56AA` | Data pointer |
| `0x56AC` | 2 | `t56AC` | Data pointer |
| `0x56AE` | 2 | `t56AE` | Data pointer |
| `0x56B0` | 2 | `t56B0` | Data pointer |
| `0x56B2` | 2 | `t56B2` | Data pointer |
| `0x56B4` | 2 | `t56B4` | Data pointer |
| `0x56B8` | 2 | `t56B8` | Data pointer |
| `0x56C4` | 2 | `t56C4` | Data pointer |
| `0x56C6` | 2 | `t56C6` | Data pointer |
| `0x56CE` | 2 | `t56CE` | Data pointer |
| `0x56D0` | 2 | `ptr56D0` | Screen/page render data pointer |
| `0x56D2` | 2 | `t56D2` | Screen/page render data |
| `0x56D4` | 2 | `ptr56D4` | Screen/page render data pointer |
| `0x56D6` | 2 | `t56D6` | Screen/page render data |
| `0x56D8` | 2 | `t56D8` | Screen/page render data |
| `0x56DA` | 2 | `t56DA` | Screen/page render data |
| `0x56DC` | 2 | `t56DC` | Screen/page render data |
| `0x56DE` | 2 | `t56DE` | Screen/page render data |
| `0x56E0` | 2 | `t56E0` | Screen/page render data |
| `0x56E2` | 2 | `ptr56E2` | Screen/page render data pointer |
| `0x56E4` | 2 | `ptr56E4` | Screen/page render data pointer |
| `0x56E6` | 2 | `t56E6` | Screen/page render data |
| `0x56E8` | 2 | `t56E8` | Screen/page render data |
| `0x56EA` | 2 | `t56EA` | Screen/page render data |
| `0x56EC` | 2 | `t56EC` | Screen/page render data |
| `0x56EE` | 2 | `ptr56EE` | Screen/data pointer |
| `0x56F0` | 2 | `t56F0` | Combat data |
| `0x56F2` | 2 | `t56F2` | Combat data |
| `0x56F4` | 2 | `t56F4` | Combat data |
| `0x56F6` | 2 | `t56F6` | Combat data |
| `0x56F8` | 2 | `t56F8` | Combat data |
| `0x56FA` | 2 | `t56FA` | Combat data |
| `0x56FC` | 2 | `ptr56FC` | Runtime descriptor-table writer selector for `1F3D:070A` (`+0x39FA + id*4` far ptr); reader is `[0x539E]` (live 0x2A0F); identity live-unverified |
| `0x56DE` | 2 | `t56DE` | **Window/menu descriptor table selector** (live `0x29D8`; same as `[53E4]`/`[53E6]`). Window records 16B at `id*16`: +0 x, +2 y, +4 width, +6 height, +8 fg, +A bg, +C cursorX, +E cursorY. Menu records at `0x90+id*16`: +2 Yoff, +4 highlight width, +6 row count, +8 selection, +0xC colour. Live table `/mnt/data/opencode/ui-window/live_descriptors.bin` |
| `0x56FE` | 2 | `t56FE` | Combat data |
| `0x5700` | 2 | `t5700` | Combat data |
| `0x5702` | 2 | `t5702` | Combat data |
| `0x5704` | 2 | `t5704` | Combat data |
| `0x5706` | 2 | `t5706` | Combat data |
| `0x5708` | 2 | `t5708` | Combat data |
| `0x570A` | 2 | `t570A` | Combat data |
| `0x570C` | 2 | `t570C` | Combat data |
| `0x570E` | 2 | `t570E` | Combat data |
| `0x5710` | 2 | `t5710` | Combat data |
| `0x5712` | 2 | `t5712` | Combat data |
| `0x5714` | 2 | `t5714` | Combat data |
| `0x5716` | 2 | `t5716` | Combat data |
| `0x5718` | 2 | `t5718` | Combat data |
| `0x571A` | 2 | `t571A` | Combat data |
| `0x571C` | 2 | `t571C` | Combat data |
| `0x571E` | 2 | `t571E` | Combat data |
| `0x5720` | 2 | `ptr5720` | Combat data pointer |
| `0x5722` | 2 | `t5722` | Combat data |
| `0x572C` | 2 | `t572C` | Combat data |

### 8. EVENT / ANIMATION STATE (Offset 0xE480-0xE48E)

| Offset | Size | Name | Description |
|--------|------|------|-------------|
| `0xE482` | 2 | `wE482` | Event word |
| `0xE484` | 2 | `wE484` | Story completion flag (set when story property 0x20 completes) |
| `0xE486` | 2 | `tE486` | Event word |
| `0xE488` | 2 | `tE488` | Event word |
| `0xE48C` | 2 | `tE48C` | Event word |
| `0xE48E` | 2 | `tE48E` | Event word |

### 9. GRAPHICS MODE / PIXEL FORMAT

| Offset | Size | Name | Description |
|--------|------|------|-------------|
| `0xB764` | 2 | `tB764` | **Render-mode word** set only by `207F:2CE1` (`0DAB:0C8F` copies `w4FBA` into it; live EGA `tB764=2`). `0`=CGA 2-bpp B800 path; `1`=Tandy/4-plane path; **`2`=EGA/VGA 320×200 4-plane** (A000 visible, AC00 composition, A400 tile atlas, A800 staged image); `3`=320-byte-row linear copy path. See [`../engine/viewport.md`](../engine/viewport.md) |

### 10. WORLD MAP VISIBILITY

| Segment | Offset | Size | Description |
|---------|--------|------|-------------|
| `[0x2A0F]` | `0x04F9` | 2048 bytes | **World Map Visibility** (bit-packed 128×128 grid, persisted in save files; old `0x3092` label corrected) |

### 11. WORLD MAP TILE BUFFER

| Location | Size | Description |
|----------|-----:|-------------|
| `246C:244B` (linear 0x26B0B) | 4096 | **World Map Tile Buffer** (64×64 grid, 1 byte/tile ID) |
| `246C:42F6` | 4096 | **World Map Source Template** (base terrain, copied to 244B at init) |
| `0x2A0F:D457` | 64 | Marker/tile id array (0x7C/0x7E/0x7F/0x80/0x81/dynamic; bit0 toggles 0x7C–0x7F animated) |
| `0x2A0F:D497` | 64 | Packed high bits: low nibble = X bits 8–11, high nibble = Y bits 12–15 (27C9 stores high byte of wordA\|wordB) |
| `0x2A0F:D4D7` | 64 | Marker X low 7 bits (not Y) |
| `0x2A0F:D517` | 64 | Marker Y low 7 bits (not X) |
| `0x2A0F:D557` | 2 | Marker slot counter (word increment; low byte compared/written; wraps at >=0x40 to 0) |

> **Descriptor table `[539E]+0x39FA` (live `[539E]=0x2A0F`):** written only by `1F3D:070A` at boot from `MECHSHAP.CMP` (`0D27` ds:0CC8→staging `246C:244B`, 27 loops cover IDs `0x00–0x177` = 376 sprites; far pointer + header `[ptr+1]=rows−1`, `[ptr+2]=cols`); not repopulated per scene; readers `0800:051B`, `0800:0E4B`, `0800:2A93`, `1631:1F73`.
| `DS:[ptr538A]:CB0C` | 2048 | **World Map Visibility bitmask** (128×128 bit-packed) |

### 12. TILE PROPERTIES

| Segment | Offset | Size | Description |
|---------|--------|------|-------------|
| `3000` | `0x32C6` | 24×0x30 | **Per-unit order/action queue** (24 combat slots; 48 B/slot = 12 ×4 B entries `{mode, packed coords}`, all-0xFF init; `3506` = row 12 base; NOT terrain) |
| `246C` | `0x7AD` | 1 per tile | **Tile property table** — a **magnitude** (not bits). Passability = `prop < t0150` (per-scene gate); reader `fn1631_0006`. See [`../world-map.md`](../world-map.md) §7a (B6). |
| `3000` | `0xCC30` | var | **BLD filename list** (array of .BLD file entries) |

### 13. SHOP / INVENTORY DATA (Offset 0xD300-0xD400)

| Offset | Size | Name | Description |
|--------|------|------|-------------|
| `0xD314` | 1 | `bD314` | Shop selection index (0-2) |
| `0xD315` | 1 | `bD315` | Shop state byte |
| `0xD316` | 1 | `bD316` | Alternative price flag |
| `0xD317` | 1 | `bD317` | Event dispatch state |
| `0xD318` | 2 | `bD318` | Event dispatch index |
| `0xD31A` | 2 | `tD31A` | Action parameter |
| `0xD31B` | 1 | `bD31B` | Action parameter byte |
| `0xD31C` | 2 | `tD31C` | Action parameter |
| `0xD370` | 4 | `dwD370` | **C-Bills** (32-bit) |
| `0xD374` | var | `aD374[]` | Per-item-type player quantity array (uint32 stride 4) |
| `0xD376` | var | `aD376[]` | Per-item-type data array (uint16 stride 2) |
| `0xD390` | var | `tD390` | Additional data |
| `0xD392` | var | `tD392` | Additional data |
| `0xD394` | var | `tD394` | Additional data |
| `0xD396` | var | `tD396` | Additional data |
| `0xD398` | var | `tD398` | Additional data |
| `0xD399` | var | `tD399` | Additional data |

### SAVE GAME LAYOUT (verified 2026-12-19)

**Container (byte-verified from `0800:32B3` load / `0800:35D3` save):** save files have
**no extension** (`Game0`… slot digit; loading reads 1 header byte and requires **`0x0C`**),
size **3913 B = `0x0F49`**, **no checksum, no compression, no overlay**. Base in the saved
memory image is **`[0x2A0F]:0xC614`** (NOT `:0xC164`; runtime game-state segment
`0x2A0F` = static selector `0x2892` in EXE DS pointer table + load `0x17D`; `0x3092` is
a separate staging segment/Reko pseudo-label, corrected 2026-12-22).

| File offset | Size | Contents |
|---|---|---|
| `0x0000` | 1 | Version byte **`0x0C`** (constant written on save; checked on load) |
| `0x0001`–`0x0F44` | `0xF44` | Raw body: `[0x2A0F]:0xC614 .. 0xD557` (body offset `k = file-1` ↔ DS `C614+k`) |
| `0x0F45`–`0x0F46` | 2 | Cursor X from `[0x246C]:A44B` (little-endian word) |
| `0x0F47`–`0x0F48` | 2 | Cursor Y from `[0x246C]:A44D` (little-endian word) |

**Verified body anchors** (`file = 1 + (DS_offset − 0xC614)`):

| File / DS | Content |
|---|---|
| `0x0001` / `C614` | 16×`0x11` unit/pilot records (`C614..C723`; includes enemy infantry records 8–15) |
| `0x0111` / `C724` | 8×`0x7D` story slots (`C724..CB0B`) |
| `0x04F9` / `CB0C` | 2048-byte world-map visibility (`128×128` bit-packed) |
| `0x0CF9` / `D30C` | 256-byte BLD state block (`D30C..D40B`) |
| `0x0D1D` / `D330` | encounter mask |
| `0x0D33` / `D346` | star-map flag |
| `0x0D5D` / `D370` | C-Bills u32 |
| `0x0D61`–`0x0D6C` / `D374`,`D378`,`D37C` | holdings u32 ×3 (DefHes/NasDiv/BakPhar) |
| `0x0D7D` / `D390` | 8×`0x1A` saved-position records (`BldPosRec`: +0 x, +2 y, +4 w4, +6 w6, +8 b8, +9 b9 mapped; row tails +0xA..+0x19 OPAQUE, includes `D40C..D44F`; row7 base D446 maps D446..D44F before `D450`). 24C2 uses b8 as group/waypoint index, b9 as timer/activity (051B draws NPC only when b9==0; `D1F9` aliases that byte), and w4/w6 as walk destination; all position aliases 4004/4036/4014/4046/4024/4056/4024/pos_save mirror 24C2 writes. Case 0x0C talk state is `BldState.blocking_ui/talk_*` (host-continuation only). |
| `0x0E3D` / `D450` | training flag; `0xE3E` also `D451` milestone byte (GAME5 `01 00`); `0x0E3F` / `D452` stored party |
| `0x0E43` / `D456` | unit-id counter |
| `0x0E44`/`0x0E84`/`0x0EC4`/`0x0F04` | marker arrays `D457`/`D497`/`D4D7`/`D517` (64 each) |
| `0x0F44` / `D557` | marker counter low byte (last body byte; high byte `D558` is outside the body) |

GAME5 cross-checks: credits `57`, holdings `{0,13326,0}`, cursor `0x0215/0xC035` (tile
`(10,26)`). The old row list (`0x0D50` C-Bill row, `0x0E30..` malformed rows) was
approximate/superseded. **C6a landed:** `btech-c/src/savegame.c/.h` implements container
parse/write + anchors and round-trips all six `original/saves/GAME1..6` byte-identically
(selftest group 28). **M1.4 live mapping landed (`b51a305`, subgroup 45):**
`saveload.c/.h` maps units/story/state aliases/pos_rec fields/credits/holdings/D450+/
stored/unit_id/marker arrays/cursor into `GameState`+`BldState`, retains raw body, and
captures mapped fields back while preserving every opaque byte/row tail → all six
`GAME1..6` load→capture→write are byte-identical. **M5.3d correction:** `CB0C..D30B`
visibility is now mapped to `BldState.visibility[2048]` and preserved on load/capture
(no longer opaque); row tails and the unmodelled `D118/D138` region remain opaque. RNG
(`3858:4FC0`) is not in the save and is not modified by load. No map id exists in the body;
load continues on MAP1 (all shipped cursors fit 64x64 MAP1); other-map saves OPEN.
Missing `INFOCOM.CMP` fails load/menu stays; invalid save original prints `DS:0601` + key
wait then continues with pre-load state (C currently stays in menu, no fake load; OPEN).

**Load menu (`0800:32B3`, boot/title + prompt audit 2026-12-22):** window 3 `(1,0x0D,0x0B,0x0B)`
at pixel (8,104) via `1E56:0281(3)`/`0388`/`03F5`/`0B5E(0x28)` — **no `0004(0)` frame draw**.
Prints `DS:05C7` (46 B) `Load Game:\rOne\rTwo\rThree\rFour\rFive\rSix\rCancel` at rows
13..20 (One y112, Two 120, Three 128, Four 136, Five 144, Six 152, Cancel 160); no wrapping.
Menu `0x28` record `0x2BCC0`: `y_off=1,width=11,rows=7,sel=0,colour=0x0E` (rows 1..7 =
One..Cancel; header not selectable); Up/Down wrap, Enter/Space confirm + record+8 write
back, ESC ignored; highlight XOR bar x8..95, y `(13+1+sel)*8..+7`. Cancel (`row 6`) →
`0800:35AD`; slot rows 0..5 patch `[0158]=row+'1'` into `DS:0154 "Game0"` (DOS names
`Game1`..`Game6`), verify `INFOCOM.CMP` present, open `Game<N>`, require signature byte
`0x0C` (else `DS:0601` invalid-game message + key wait), read `0xF44` bytes to `3092:C614`
+ 2-byte cursor X to `246C:A44B` + 2-byte cursor Y to `246C:A44D`. Load prompt/first-time exact line layout is pinned in
`docs/engine/main-loop.md`; live state wiring of `0800:32B3` landed in M1.4 (`b51a305`,
`saveload.c`; Save/Load action-menu wiring landed M5.3a `b467e49` below).

**Verified file size (2026-12-18, byte-checked):** all six shipped saves
(`/home/velteyn/projects/Reversing/BATTLETECH_CHI/GAME1..6` and `original/saves/GAME1..6`)
are **3913 bytes = 0x0F49**. The "4096 B" label in the frozen Godot `SaveManager.cs` and
`docs/archive/godot-track/progress.md` is wrong; `SaveManager` also indexes a DS offset (`0x0D30C`)
inside its 4096-byte buffer and assembles the cursor big-endian — treat that parser as
broken, not evidence. Observed `GAME5` == `GAME5.disabled` byte-exact; `GAME1` ==
`GAME1.bak`; `radiff2 -n GAME1 GAME5` = 272 differing bytes. SHA-256: GAME1
`6aa74a4722c6ddd8ae444e35097524535f744430f92e3c8601774d97487d7f1d`, GAME2
`46ed90e32b3added16805b21a6d056bc873e4994886cf0c94855948e62aff291`, GAME3
`9993d6e8bf2b950a95fa982be09acf2ebecef1605900c29657424ed6d62a12b9`, GAME4.disabled
`dd141c418b9eaa96cf6bb85750f345aedb3cb8421a2a624e8931c3563e7cf91`, GAME5
`973ac8eb8600ee59d85b00c1ff8d99a7710c358277dc7f3fb90850b186be815c`, GAME6
`ff561b78d2378a81a0af3dbdba9967fcd9ed77974c255595763b28e9263490ed`. Note `GAME1` is
not a single file: `original/saves/GAME1` differs from `BATTLETECH_CHI/GAME1` (and
`GAME1_ghidramcp`); pin path+hash.

### Infantry Character Format (17 bytes each)

| Offset | Size | Field | Description |
|--------|------|-------|-------------|
| +0x00 | 1 | Character ID | Character type |
| +0x01 | 1 | Body | Body/RPG stat |
| +0x02 | 1 | Dexterity | Dexterity/RPG stat |
| +0x03 | 1 | Charisma | Charisma/RPG stat |
| +0x04 | 1 | Bows&Blades | Skill: Bows & Blades |
| +0x05 | 1 | Pistol | Skill: Pistol |
| +0x06 | 1 | Rifle | Skill: Rifle |
| +0x07 | 1 | Gunnery | Skill: Gunnery |
| +0x08 | 1 | Piloting | Skill: Piloting |
| +0x09 | 1 | Tech | Skill: Tech |
| +0x0A | 1 | Medical | Skill: Medical |
| +0x0B | 1 | Weapon | Equipped weapon type |
| +0x0C | 1 | Unknown | Unused/padding |
| +0x0D | 1 | ArmourType | Equipped armour type: 0=None, 1=Flak Vest (max 25), 2=Flak Suit (max 40), 3=Lt Env Suit (max 30), 4=Hv Env Suit (max 50), 5=Ablative (max 50). Max table `DS:0x4DDB` (file `0x3EF8B`); names file `0x3E852`. Type >1 halves infantry move (`1000:3F24`). Enemy gen rolls 0–3 only |
| +0x0E | 1 | ArmourValue | Current armour value |
| +0x0F | 1 | Health | Current health |
| +0x10 | 1 | Unknown2 | Unused/padding |

### Mech Data Format (125 bytes each, stride 0x7D)

> **Canonical layout (live-verified 2026-12-17 against GAME5 slots, wrap-up `0728:013E`/`020A`,
> and the `0FAE:11AB` crit bands).** Only the rows below are verified; `+0x28..+0x32` and
> `+0x69..+0x7C` are not re-audited yet (old rows that claimed `EngineHeatSinks`/`CurrentAmmo`/
> `WalkMove`/`JumpMove`, `MaxActuators`/`MaxAmmo`, and the `+0x35..+0x57` critical layout were
> inconsistent with live bytes and have been removed).

| Offset | Size | Field | Verification |
|--------|------|-------|--------------|
| +0x00 | 16 | Name (ASCIIZ, null-padded) | live/current |
| +0x10 | 1 | Tonnage | live/current |
| +0x11 | 11 | CurrentArmour[11] | live-verified (`+0x11..+0x1B`) |
| +0x1C | 8 | CurrentStructure[8] | live-verified (`+0x1C..+0x23`) |
| +0x24 | 4 | CurrentActuators[4] | `+0x24`/`+0x25` nibbles verified by crit handler; `+0x26` read by heat `wLoc06`; `+0x27` unverified |
| +0x28 | 11 | engine/ammo/movement fields | **not re-audited** (contested legacy offsets) |
| +0x33 | 7 | crit/equipment band for structure loc `0x1C` | verified via `0FAE:11AB` band table (`+0x33..+0x39`) |
| +0x3A | 7 | crit/equipment band for loc `0x1D` | verified (`+0x3A..+0x40`) |
| +0x41 | 7 | crit/equipment band for loc `0x21` | verified (`+0x41..+0x47`) |
| +0x48 | 7 | crit/equipment band for loc `0x22` | verified (`+0x48..+0x4E`) |
| +0x4F | 2 | crit/equipment band for loc `0x1E` | verified (`+0x4F..+0x50`) |
| +0x51 | 2 | crit/equipment band for loc `0x23` | verified (`+0x51..+0x52`) |
| +0x53 | 2 | crit/equipment band for loc `0x20` | verified (`+0x53..+0x54`) |
| +0x55 | 1 | crit/equipment band for loc `0x1F` | verified (`+0x55`) |
| +0x56 | 11 | MaxArmour[11] | live-verified (`+0x56..+0x60`; wrap-up reads `0x45+loc`) |
| +0x61 | 8 | MaxStructure[8] | live-verified (`+0x61..+0x68`; wrap-up reads `0x45+loc`) |
| +0x69 | 20 | remaining max/aux fields | **not re-audited**; `+0x75..+0x78` used by crit handler/heat aux (source partly open) |

## Reko Code Sub-Segments (within segment 0x0000)

These represent code sections within the main code segment, as labeled by Reko:

| Reko Name | Linear Offset | Description |
|-----------|--------------|-------------|
| `UNBTECH_0800` | 0x0800 | Main game loop (`fn0800_0000`), SPACE menu handlers, key dispatch |
| `UNBTECH_0D27` | 0x0D27 | Setup/init functions |
| `UNBTECH_0DAB` | 0x0DAB | Combat enemy spawning, random encounter setup |
| `UNBTECH_0FDC` | 0x0FDC | BLD loader/decrypt, bytecode interpreter (`fn0FDC_0008`, `fn0FDC_01C0`, `fn0FDC_1D30`) |
| `UNBTECH_11B8` | 0x11B8 | Room handler dispatch (`fn11B8_0D58`), encounter probability control |
| `UNBTECH_135D` | 0x135D | Location/building graphics + room helpers (`fn135D_0004` entry etc.; no DISP/LOAD/INIT/CLEAR dispatch table) |
| `UNBTECH_1431` | 0x1431 | Map rendering, star map |
| `UNBTECH_1467` | 0x1467 | Mode trigger functions |
| `UNBTECH_1543` | 0x1543 | Numeric input (`fn1543_0CDE`), utility functions |
| `UNBTECH_1631` | 0x1631 | Story properties (`fn1631_11AB`), LoS stepping (`fn1631_0006`), display |
| `UNBTECH_183B` | 0x183B | Combat initialization, enemy population |
| `UNBTECH_1AE8` | 0x1AE8 | Combat narrative dispatch |
| `UNBTECH_1CD3` | 0x1CD3 | Room/building interaction dispatcher (47 cases, `fn1CD3_0004`) |
| `UNBTECH_1E56` | 0x1E56 | Text renderer (`fn1E56_03F5`), scancode remapper (`fn1E56_0D1D`) |
| `UNBTECH_1F3D` | 0x1F3D | Border drawing dispatch (`fn1F3D_06C3`) |
| `UNBTECH_1FC5` | 0x1FC5 | Additional UI functions |
| `UNBTECH_204B` | 0x204B | Sound/interrupt handler |
| `UNBTECH_207F` | 0x207F | Screen rendering, blitter (`fn207F_24D7`), tile compositing (`fn207F_18EF`) |
| `UNBTECH_246C` | 0x246C | Tile property table, screen buffer functions |
| `UNBTECH_2FE8` | 0x2FE8 | Data segment |
| `UNBTECH_3056` | 0x3056 | Data segment (small) |
| `UNBTECH_3058` | 0x3058 | Data segment (small) |
| `UNBTECH_305B` | 0x305B | Data segment (small) |
| `UNBTECH_3092` | 0x3092 | Data segment (save game buffer, tile buffer) |
| `UNBTECH_3EDB` | 0x3EDB | Story text strings, data |

## Graphics / VGA Memory

| Address | Size | Description |
|---------|------|-------------|
| `A000:0000` (phys `0xA0000`, aperture `0x0000`) | 0x2000/plane | **Visible framebuffer** (320×200 4-bit, 4 bit-planes sharing every offset, row stride 40 B; live plane-select dump matches screenshot 64000/64000) |
| `A400:0000` (aperture `0x4000`) | 0x2000/plane | **Tile atlas**: 256 × 16×16 px × 4 bpp (32 B/tile/plane); read by `1B71/1BDF/1C83` via `DS=A400` |
| `A800:0000` (aperture `0x8000`) | 0x2000/plane | **Staged 4-plane image page**: `0260` expands nibble staging `1DE9:244B` into it; `1F3D:0086` blits it to `A000` via `245C` |
| `AC00:0000` (aperture `0xC000`) | 0x2000/plane | **Map composition page** (4 planes): `207F:18EF` composes 13 rows × 13 full tiles + half-width side byte; `1F3D:06C3` → `245C` commits cols 13..39 to `A000` |
| `B800:0000` | 32768 | CGA/text-mode path (not visible in EGA mode 0Dh) |

The 4 planes are selected via VGA Graphics Controller index 4 (Read Map Select) / sequencer map mask; they are **not** at `+0x2000` offsets in the CPU address space. Old "AC00 1-bpp plane / planes 1–3 zero" and odd/even `plane*0x2000` notes came from reading only the selected plane (corrected live 2026-12-17).

**`0x569E` selector**: the word at `DS:0x569E` holds the game-state segment (`0x2A0F` live), not a struct containing `w4FBA`. `w4FBA` lives at `0x3858:0x4FBA`.

## Tile Buffer Layout (Segment 0x3092)

| Field | Description |
|-------|-------------|
| `4100 tiles × 128 bytes` | Tile animation buffer (3 pages, page select by `w5800` counter 0-1-2-0) |
| Source offset formula | `(w5800 << 7) + 0xD582` (54658 decimal; `0800.asm` uses `0D582h`; old `D58A` was a typo) |
| Copy function | `fn207F_28A8` — 128-byte memcpy |
| Animation guard | `w3988` (0x2A0F:3988): nonzero skips `240B` swap; 0 cycles `w5800` 0→1→2 and updates 10 tiles from `3092:D582+(w5800<<7)` via table `DS:0x4B0` (`0A9F`→`A400` on adapter 2; `28A8` staging otherwise). Values 1/2/3 set during map/building tile-page loads |

## Known Combat-Related Memory

### Weapon Data (runtime `DS:0x2ED8`, file offset `0x3D088`, 17 bytes per weapon, 33 weapons)

> ✅ **Corrected 2026-09-29 (WIP C5).** The old "segment 0x2000" and the shifted `+0x0A…` offsets were
> wrong. Canonical verified layout is [`../combat-system.md`](../combat-system.md) §21 §4.

| Offset within weapon record | Size | Field |
|----------------------------|------|-------|
| `+0x00` | 10 | Name (ASCIIZ) |
| `+0x0A` | 1 | Unused (always 0) |
| `+0x0B` | 1 | Damage (per-missile for cluster) |
| `+0x0C` | 1 | bit 7 = personal/infantry weapon; bits 6-0 = cluster column |
| `+0x0D` | 1 | high nibble = minimum range; low nibble = heat per shot |
| `+0x0E` | 1 | range bands: bits 7-5 = short, bits 4-0 = medium |
| `+0x0F` | 1 | long range |
| `+0x10` | 1 | skill class (0 blades, 1 pistol, 2 rifle, 3 gunnery, 4 kick) |

Record byte at `ES:[SI+0x2EE4]` (17-byte stride, record `+0x0C`): bit 7 = personal/infantry weapon,
low 7 bits = cluster column (1 = single-shot). **Not** an ammo count — ammo lives on the mech struct.

Record byte at `ES:[SI+0x2EE3]` (record `+0x0B`): damage (per-missile for cluster: LRM=1, SRM=2).

### Combat System Variables (Stack Frame)

In the combat handler `ghidra_guess_1000_458C_1458C`:

| BP Offset | Size | Description |
|-----------|------|-------------|
| `[BP-0x78]` | 24 | Per-unit combatant state array |
| `[BP-0x42]` | 1 | Stage counter (0..0xB, 12 stages, selects AI target preference) |
| `[BP-0x30]` | 2 | Computed Target Number (TN) |
| `[BP-0x28]` | 1 | Unit ID loop counter (0..0x17) |

### Heat System

| Memory Location | Size | Description |
|-----------------|------|-------------|
| `ES:[BX+0x92]` | 1 | Player heat pool (accumulated, cleared end-of-round) |
| `ES:[BX+0x6E]` | 1 | Player heat penalty accumulator (copied from pool, capped at 30) |
| `ES:[BX+0x8A]` | 1 | Enemy heat pool (accumulated; cleared end-of-round like player pool — verified `0FAE:0C63`, see [`combat-system.md`](combat-system.md) §24.2; old "NEVER cleared" claim superseded 2026-12-17) |
| `ES:[BX+0x66]` | 1 | Enemy heat penalty accumulator |

### Per-Unit Story State (inside Eq_107947 struct, stride 0x7D)

| Struct Offset | Size | Field |
|---------------|------|-------|
| `+0x00` | 1 | Generic per-story status byte |
| `+0x04`-`+0x05` | 2 | Nibble-packed flag fields |
| `+0x06` | 1 | Timing/counter nibble |
| `+0x24` | 1 | Skill modifier byte (popcount low 3 bits → 0-3) |
| `+0x25` | 1 | Second skill modifier byte |
| `+0x27` | 1 | AI target validation (non-zero = valid target) |
| `+0x33`~`+0x55` | 35 | AI target preference table (each byte = target_slot_id + 1, range 0x10-0x20) |
| `+0x55` | 1 | Counter for property 0x20 (capped at 3) |
| `+0x56` | 1 | Counter for property 0x20 (capped at 2) |
| `+0x57` | 1 | Story state byte: 0=Training, 1=Citadel Attack, 2=Post-Attack |
| `+0x58` | 1 | One-shot latch for property 0x1F |

### ANM Animation Playback (verified 2026-09-29 — WIP C11b)

`O*.ANM` are 88×88 EGA animations (see [`../formats/anm-format.md`](anm-format.md)). The top-left panel
plays them on demand via a **single generic player**. Full detail: [`../combat-system.md`](../combat-system.md) §28.1/§28.1a.

| Address (r2 phys) | Reko | Purpose |
|-------------------|------|---------|
| `0000:48B7` | `0170:48B7` (`0000:5FB7`) | **`play_anm(index, mode)`** — writes `'O'` at `ES:[0x12]` (seg from `[0x53FE]`), builds `"O<index>.ANM"`, loads, loops decode+blit until the stop flag clears |
| `1000:AC12` | `1000:C312` | per-frame decoder (one call = one `0xF20` byte frame; big-endian extended run; `xor es:[di],al`) |
| `19EF:23EC` | | decoder wrapper (sets `DS=0x1DDC`, `DI`, `ES`; jumps into the loop) |
| `0170:1AFD` | | decode **one** frame + blit (reads the ANM source far pointer from `[0x53C2]:0x64`/`0x66`) |
| `19EF:24D7` | (`207F:24D7`) | framebuffer blitter, 4 `tB764` cases (mode 2 = 4-plane latch copy AC00→A000) |

| Location | Description |
|----------|-------------|
| `DS:0xB78A` | blitter source offset (`245C` arg 1) |
| `DS:0xB78C` | blitter source **segment** |
| `DS:0xB78E` | blitter destination offset |
| `DS:0xB790` | blitter destination segment |
| `DS:0xB792` / `0xB794` | source X / source Y (scaled per mode by `245C`) |
| `DS:0xB79A` / `0xB79C` | clip width / height (`24D7` clamps to mode max, e.g. 0x28×0xC8 in mode 2) |
| `DS:0xB79E` | source row stride (used by `28EB`) |
| `DS:0x53FE` | segment of the **filename buffer** (`0xA800`); `ES:[0x12]` = `'O'` |
| `DS:0x53C2` | segment of the **ANM decode workspace**; `+0x64`/`+0x66` = ANM source far pointer |
| `DS:0x53C4` | segment; `+0xE48A` = frame-loop stop flag |
| `DS:0x545C`,`0x545E`,`0x5462` | scene/state segment pointers used by the scene handler `fcn.00007dc8` |
| `DS:0x141A` | **BLD entry scene→ANM index table** (26 bytes in `world_bld_name` order, file `0x3B5CA`, anchor `DS_141A_bld_scene_anm`): `0FDC:008E..00AC` calls `0800:48B7(byte,1)` when nonzero. Values `0,17,0,21,21,18,0,0,18,0,20,19,0,0,0,21,0,0,0,0,0,0,0,0,0,0` → CITADEL O17, REPAIR/GARAGE O18, PARTY O19, ARENA O20, WEAPON/ARMOR/WEAPON2 O21 |
| `0x1DDC:0x42F6` | ANM stream buffer (the loaded `O*.ANM`) |

### Combat Sprite System (MECHSHAP) — WIP C11

Unit sprites (24×24) come from `MECHSHAP.CMP`; the sprite sheet is tokenised into a runtime table.

| Location | Description |
|----------|-------------|
| `DS:0x56FC` | → runtime **sprite table**; entry `id*4` at `+0x39FA` = pointer + pitch. Filled by `18AD:070A` (*Extract_Sprites_From_MECHSHAP*) |
| `DS:0x55C0` | → sprite table **read** by the blit `1000:1983(id, x, y)` |
| `3092:0x4614` | `MECHSHAP.CMP` load buffer |
| — | ids: `0x78`-`0x7B` Locust walks, `0xA2`-`0xA5` Commando, `0x7C`/`0x7D` Fire, `0x7E`/`0x7F` Impact, `0x80`/`0x81` wrecks |

> Sound-cue sequencer (verified vs real bytes; WIP C11 follow-up, see
> [`combat-system.md`](../combat-system.md) §28.1): the player (`1000:7C52`; Reko label `1000:9352`)
> resolves cue id N (1-based) to the Nth `00 00`-terminated entry of the word table at `DS:0x5008`
> (file `0x3F1B8`, 18 entries) and plays it through the `187F` PC-speaker API (`0x1C` PIT init,
> `0x30` tone on, `0x51`/`0x67` speaker off, `0x7D` toggle, `0xA9` delay). Command header `w ≤ 0x3E8`
> = 3-word tone (`freq`→`0x5700:0x3984`, `dur`→`0x5702:0xE48C`); `0x3E9/0x3EA/0x3EB/0x3EC` = 6/7/7/7-word
> programmed sequences → `0x5704:0x6C`, `0x5706:0x3776`, `0x5708:0x4312`, `0x570A:0x398A`
> (+ `0x570C:0`, `0x570E:0x39F4`, `0x5710:0x4000`, `0x5712:0x4034`, `0x5714:0x62`;
> `0x5716:0x398C`, `0x5718:0x39A2`, `0x571A:0x39F6`, `0x571C:0x3FF2`, `0x571E:0x9C`).
> Static word `DS:0x5006` = 5 (file `0x3F1B6`); runtime `0DAB:0C8F` overwrites it with
> `max((w3FF4-4)/6,1)` (calibrated; C parser uses static 5 HARNESS). Guarded by
> `DS:[0x15C] ≠ 0` in the `0000:30BF` wrapper (true offset `0000:19BF`).

## Known Data Tables

| Segment | Offset | Description |
|---------|--------|-------------|
| `DS:[0x5436]` | `0x2DF8` | Enemy mech pool table (3 light mech templates) |
| `DS:[0x566C]` | `0x2E5E` | Cluster hits table (LRM/SRM) |
| `DS` | `0x311A`-`0x313A` | 8-direction delta tables for LoS stepping |
| `DS` | `0x328A`/`0x329A`/`0x32AA`/`0x32BA`/`0x32CA` | 8-direction movement vectors |
| `DS:[0x5460]` | `0x4602` | **Building slot→index table** (16 bytes; live selector → seg `0x2A0F`). Maps the local-map building slot to the MTP building-name index. See [`../formats/map-bld-triggers.md`](../formats/map-bld-triggers.md). |
| `DS` | `0x4F26`/`0x4F28` | Hospital cost table |
| `DS` | `0x4F44`/`0x4F46` | Weapon price table (11 u32 entries; entry10 inferno `0x4F6C`=1500; entry11+ overlaps `0x4F6E` OPEN) |
| `DS` | `0x4F6E` | Garage service cost table |

## Still Unknown / Gaps

1. ~~**SoundBlaster/PC Speaker data** — Segment 204B handles interrupt 0x08/0x1C, but format of sound/music data is unknown~~ **WONT_DO**: Irrelevant for reconstruction, replaceable with modern audio
2. ~~**ANM animation file mapping**~~ **DECODED (2026-09-29; BLD entry table 2026-12-27e)** — a single player `0000:48B7 play_anm(index, mode)` builds `"O<index>.ANM"`; combat calls it with `O16`/`O5`/`O2`/`O0`, startup uses `O15`, and **BLD entry scene clips** use the 26-byte `DS:0x141A[bld_index]` table (file `0x3B5CA`, fixture `DS_141A_bld_scene_anm`; `0FDC:008E..00AC` → `48B7(scene,1)`; CITADEL O17, REPAIR/GARAGE O18, PARTY O19, ARENA O20, WEAPON/ARMOR/WEAPON2 O21). See the "ANM Animation Playback" table above, [`anm-format.md`](anm-format.md) and [`../combat-system.md`](../combat-system.md) §28.1a. *(Remaining OPEN: other direct `48B7(cond,action)` callsite mapping outside BLD entry/startup/combat/arena.)*
3. **Exact tile dimensions and animation frame mapping** in segment 0x3092 tile buffer
4. ~~**Complete BLD index translation table** at `0x4602`~~ **DECODED (2026-09-28)** — building slot→index, see [`../formats/map-bld-triggers.md`](../formats/map-bld-triggers.md)
5. **`w3988` tile/location graphics load state** — resolved 2026-12-17: 0 = animation page swap allowed; nonzero suppresses `0800:240B`; 1/2/3 set during map/building tile-page loads (see §Game state/Graphics memory notes).
6. **Item-to-unit ammo bridge** — RESOLVED (independent systems, `combat-system.md` §19). **Still open:** the ammo struct offset itself (`+0x27` at code sites vs old `+0x29/+0x6F`) — audit pending (§19)
7. **`fn1CD3_0004` case 0x05 C618 anomaly** — Post-buy increment suggests packed type/count encoding
8. **`tB764` mode 0x03** — VGA mode X used in combat/stat screens? Stride 0x0A00
9. **Most function parameter structs in Eq_5 union** — The Reko `Eq_5` union has 70+ member types, most unnamed
10. **Complete BLD filename mapping** — Which maps reference which BLD files via translation table
11. **Enemy infantry records — FOUND (2026-12-16, static + live E-site).** Path A damage block (entry `0x135d8`) sets `[BP-0x0C] = B28−4`, minus 4 more if `≥0xC` (effectively `B28−8` for slots ≥16: `B28=0x10→8`, `0x13→11`), then writes `ES:[0x11•idx − 0x39DE]` / `ES:[0x11•idx − 0x39DD]` with `ES=[0x5648]` (`0x30B6` live) → wrap to **`0xC614 + 0x11•idx + 0x0E` (armor) and `+0x0F` (health)** in the same 16-record × `0x11` (`0x110` bytes, ends exactly at story slots `0xC724`) array as the pilot records. Live E-site frame (4-humans battle, 2 stops): `B28=0x10`, `[BP-0x0C]=8`, weapon `0x10` then `0x11` (ML/LL), TN 7/5, `[BP-0x34]=1`, `[BP-0x7C]=0x7f`; array reads: rec0–2 our pilots (`28 50`, `28 78`, `00 5A`), rec3–7 zero, rec8–14 enemy infantry (e.g. rec8 `0D 46`, rec9 `11 46`, rec10 `0C 1E`, rec11 `0F 46`, rec12 `11 46`, rec13 `0D 3C`, rec14 `14 32`). No Path-A hit landed before the humans fled (rolls missed), so the live damage delta is still unobserved (optional confirmation); destination is static + array live.
12. **`0x0FAE:11e2` 19DD caller — ROUTING CLOSED LIVE (2026-12-16, dosbox rig).** Retaddr = 19DD call at link `0x0E31:0x11DD` (file `0x128ED`, `9A DD 19…`) inside fn link `0x0E31:0x11AB` (file `0x128BB`, runtime seg `0x0FAE` = link `+0x17D`) — the crit equipment-damage flagger mapped 2026-11-07 (`.Critical!`, `0x80` prop-band flags; [`combat-system.md`](../combat-system.md) §25.5e). Exactly 2 static callers (exhaustive `9A AB 11`), both in the fire-routine damage loop (`1465:0BDE/0C8D`, reproducing the 11-08 mapping), args `([BP-0x60],[BP-0xC])`, guards `0x1C ≤ [BP-0x60] ≤ 0x23`. **dr8 live (22 trips, correcting the old "~15"):** strictly post-A / pre-next-Q, hits only (0/6 misses), 17/36 hits, 5 shots trip both sites (now known to be consecutive passes, not one); R-snap `SI` = firing shot's weapon×`0x11` (live-confirmed: SI = `[BP-0x48]×0x11`), `AX` = `0x7D`×arg1 ∈ {`125` (arg 1, 14 trips), `625` (arg 5, 8 trips)} — live-confirmed fire-routine AX at site (loop-head `mov ax,0x7D` + `imul [BP-0xC]`). **ROUTING CLOSED LIVE (dosbox rig, 10 site-trips):** guard values always `[0x1C,0x23]`, never armor-band — `[BP-0x60]` holds per-pass recomputed codes (rewritten only at `0x13B20`); site-2 is Route-B-only (main path's `0x13A75` arm exits on every branch), so **doubles = consecutive passes**. `.Critical!` ⟺ invocation (6/6: 5 dr8 doubles + Rex SRM4 live); `0x80` marking separately gated (4/17). **V0 + arg1 CLOSED LIVE (2026-12-16, dosbox rig, 37-stop mech battle "1 Mech + 6 humans", 4 breakpoints A/E/0BDE/0C8D):** (i) same-shot pairs — at A `0x0A47` stop `[BP-0x60]` = armor-band hitloc (`0x11–0x18`); the very next crit-site stop for the same shot (identical `[BP-0x48]`/`[BP-0x28]`/`[BP-0x0C]`/`[BP-0x30]`) shows `[BP-0x60] = A+0x0B` in the guard band: `0x11→0x1C`, `0x12→0x1D`, `0x13→0x1E`, `0x16→0x21`, `0x17→0x22`, `0x18→0x23` (both site-1 `0x0BDE` and site-2 `0x0C8D` pairs observed); repeated Route-B passes step the code within band (`0x21→0x22`, `0x1C→0x1D`). The cell is rewritten by the `0x1122` transform before the crit calls, so the guard always sees crit-band codes. (ii) arg1 = `[BP-0x0C]` = **normalized target index** (`B28` if <`0xC`, `B28−8` if ≥`0xC`): live `B28=0xC→4` with `AX=0x7D×4=0x1F4` (500); `B28=0`→`0`, `AX=0`; earlier dr8 `B28=13`→5 (625), 125 = index 1. So AX is the target actor's index, not a ledger side. **Remaining bounded opens:** all crit-path items now closed — pool init decoded (`0x13888` `ES:[SI+0x2EE3]` × cluster table `[0x2E5E]` when flag>1; kick branch `0x13810` ÷5), and the "A-hits with no crit trip" are explained: pass 1 runs on armor; only `pool > armor` (Route-B) carries to structure via the `0x1122` `+0x0B` transform and reaches the crit calls in pass ≥2 (armor-absorbed hits exit with pool=0 before the guard). Memory-change watch never fired while values changed 8× (agent quirk — do not rely on it); optional live confirmation of the enemy-infantry damage delta (gap 11).
13. **c00 cluster-gate trip — RESOLVED (doc error, not an anomaly).** The lone C-trip is dr7 shot 0: enemy-12 **SRM2** — frame `[BP-0x48]=0x1D` (weapon idx 29 = SRM2), `SI=0x1ED` (`0x1D×0x11`), `[BP-0x30]=3` (TN), `[BP-0x28]=0` (target slot 0), `[BP-0x60]=0x11` (hitloc LA), `[BP-0x7C]=2` (pool = damage byte) — a legitimate cluster roll for a cluster weapon (flag > 1). The "flag-1 MGm shot with no following cluster-R" description was a doc error; dr8 had 0 C-trips (`drain.log` `c:0`, no C snap). No open item.
14. **Q-breakpoint trap flake mechanism** — ~1–2% of 0971 executions don't trip `CPU_EXECUTION_ADDRESS` at live `0x14FC1` (proven by R-trail: hitloc 19DD call fires, compare follows, no Q-trip; dr6 ×2, dr7 ×2, dr8 ×1, dr5 clean). No static path exists (exhaustive axt + single caller). Emulator-side cause unknown; R-trail pairing is the required verification.
15. **Dismount vs template (Rex) — evidence now favors dismount, not proven.** C614 slot 1 `+0x0C`: `1→8` exactly when Rex's Rifle E-volley starts; paired siQ=125 ML fire stops after q06 (arrival 99) while E-runs start at arrival 185; his mech is never destroyed (post-battle armor intact in 7 locations) yet keeps absorbing paired hits; actuator byte 0 `0xF5→0x05` and crit-zone `+0x33` `0x11→0x91` flip across the q06→e00 window. Bare-name prologues track the Rifle, `'s Mech` tracks paired ML — consistent with mounted-then-dismounted. Remaining alternative: pure template-by-weapon with an unexplained ML ceasefire. Next decisive probe if ever needed: pilot-location memory for Rex during an E-run, or a battle where the dismounted pilot is killed.
16. **Deep-water block trigger — ✅ RESOLVED (2026-12-17, static + live).** The string "The water is too deep that way." (file `0x3a5c0`, DS:0x410) is printed by the world-map arrow-key handler static `0x1C12` (file `0x5012`; live `0x0824:0x1C12`). On a move at an 8-tile block edge it maps direction via `DS:0x4A0` to slot 1–8 in the 9-byte block-code neighbourhood at `ES:0x7A4` (3×3 of 8×8-tile blocks, refreshed from grids `ES:0x424`/`ES:0x664` ORed per block); if the selected neighbour code is `0x0F`, it sets `bD55C=1`, prints `0x410`, and blocks the move. **Live:** tile `(39,34)` (block `(4,4)`) pressing Right hit the check with east block `(5,4)=0x0F`, dialog shown, cursor unchanged. The per-tile property `0x0F` (`tile ids 0x0F/0x48/0xA2`) is unrelated. See `docs/world-map.md` §7b.


---

# Appendix: Address Reference (by code segment / function)

> Merged from the former `reference/ADDRESS_REFERENCE.md`. This is the
> segment/function-oriented complement to the DS-offset map above.

## 1. CODE SEGMENTS (EXECUTABLE SECTIONS)

### Combat System Segments

| Segment | Linear Range | Description | Source File |
|---------|-------------|-------------|-------------|
| `19EF` | `0x1A861-0x1BCE8` | Movement, RNG, fire phase, grid adjacency, damage application | `GeneratedCode18.cs`, `GeneratedCode19.cs` |
| `1000` | `0x105C5-0x14672` | Combat loop, targeting, LoS/range check, weapon data access | `GeneratedCode13.cs`, `GeneratedCode10.cs`, `GeneratedCode11.cs` |
| `0000` | `0x30DD-0x3113` | 2D6 to-hit roll generator | `GeneratedCode1.cs` |

### BLD / Story Segments

| Segment | Description |
|---------|-------------|
| `0FDC:0008` | fn0FDC_0008 — BLD entry point: maps slot index (`DS:4602` for <0x12/<0x16), `1D30` load, **`DS:141A[bld]`→`0800:48B7(scene,1)` entry clip**, `01C0` interpreter, outer epilogue window4 clear/window3/`4CAC(1)`, conditional arg0x14&D342→`135D:0004` |
| `0FDC:01C0` | fn0FDC_01C0 — Bytecode interpreter (opcodes 0xE4-0xFF) |
| `0FDC:05F7` | fn0FDC_05F7 — Reads 16-bit LE absolute jump offset |
| `0FDC:1D30` | fn0FDC_1D30 — Prepares buffer for BLD data |
| `0FDC:13DE` | fn0FDC_13DE — Hospital/unit selection UI |
| `0FDC:15E6` | fn0FDC_15E6 — Garage/swap unit selection UI |
| `0FDC:17B9` | fn0FDC_17B9 — Close shop/action |
| `0FDC:1C9B` | fn0FDC_1C9B — Dispatch target |
| `0FDC:1A26` | fn0FDC_1A26 — Dispatch target |
| `1CD3:0004` | fn1CD3_0004 — Room/building interaction dispatcher (47-case switch, 0x01-0x2F) |
| `1CD3:17C6` | fn1CD3_17C6 — window **7** helper: `1E56:0281(7)`, `1E56:0388` clear, `1E56:0004(0)` 9-patch frame 0. Used before building prompt (`0800:1C12:1E02`) and failure/cleanup prompts; not a renderer/dispatcher |
| `1E56:03F5` | fn1E56_03F5 — Control-code text interpreter (0x0D newline; 0x02 flush+next bg; 0x06 flush+next fg; 0x09 flush+next cursorX; 0x13 pad-to-column; 0x20 wrap; bit7 mask+terminate; 44-byte line/word buffers) |
| `1E56:0388` | fn1E56_0388 — Window clear/fill bg via `1F3D:01FB` then cursorX/cursorY=0 |
| `1E56:0281` | fn1E56_0281 — Load window descriptor from `[56DE]:id*16` (saves live fg/bg/cursor to prior descriptor if [4FA2]!=0) |
| `1E56:0004` | fn1E56_0004 — 9-patch window frame: corners via `275C`, edges via `01E7`, shapes from `[4FA4]/[4FA6]` (5 far ptrs to 0x29D8 shapes 0x350/0x338/0x320, 12 words each, sentinel `0x00FF`; ids 0..4) |
| `1E56:01E7` | fn1E56_01E7 — Shape-run stamper `(shapeOff,shapeSeg,startIdx,x,y,count,dir)` cycling cells; sentinel `0x00FF` (not 0xFFFF) |
| `1E56:07CB` | fn1E56_07CB — Line flush/scroll: pad+draw via `00D5`, scroll window rows via `245C` when curY≥height |
| `1E56:0A3B` | fn1E56_0A3B — Copy one 8×8 cell from frame page (adapter2 `0313` planar; others stride 0x28/0x50 word copies) |
| `1E56:0AE5` | fn1E56_0AE5 — Allocate count*32 heap via `05BC`, copy cells via `0A3B`, return far ptr DX:AX |
| `1E56:0B5E` | fn1E56_0B5E — Highlight-bar menu (record `[56DE]:0x90+id*16`; Up/Down wrap, Enter/Space confirm, ESC ignored; returns selection) |
| `1E56:0D1D` | fn1E56_0D1D — Navigation key normalizer (W/w/8 Up, X/x/2/` Down, A/a/4 Left, D/d/6/0x0C Right, Q/q/7/\ Home, Z/z/1 End, E/e/9 PgUp, C/c/3 PgDn; arrows pass through) |
| — | `fn1E56_021D` does **not** exist (0x021D is inside 01E7; cursor reset is 0388) |
| `11B8:0D58` | fn11B8_0D58 — Room handler dispatcher |
| `11B8:0002` | fn11B8_0002 — Viewport/tile display |
| `11B8:080A` | fn11B8_080A — Building name/text overlay |
| `11B8:0925` | fn11B8_0925 — Text overlay |
| `11B8:104E` | fn11B8_104E — Render dispatch |
| `11B8:152F` | fn11B8_152F — Render dispatch |
| `11B8:1762` | fn11B8_1762 — Ammo-purchase screen (party menu, per-round price `DS:0x2046+id`, no RNG) |
| `1631:11AB` | fn1631_11AB — Story property handler (properties 0x1C-0x23) |
| `1631:163E` | fn1631_163E — Counter/sequence operation |
| `1631:1FDF` | fn1631_1FDF — Repair/heal display function |
| `1631:0006` | fn1631_0006 — LoS pathfinding tile-step |
| `1AE8:000C` | fn1AE8_000C — Combat narrative handler |
| `1F3D:06C3` | fn1F3D_06C3 — Border dispatcher |
| `1F3D:0259` | fn1F3D_0259 — Blocking key read/ring buffer `[56F4]:39F8`, 0x68→0x48 remap, `0006` tick waits, `207F:3BDC` kbhit; extended-key negation is in `207F:0B8A` |
| `1F3D:086A` | fn1F3D_086A — delay `1F3D:0006(0x32)` + `0800:2A2B` key/display wait loop (not room text render; BLD F2) |
| `1F3D:03EB` | fn1F3D_03EB — Mode-specific rendering param lookup |
| `1F3D:0006` | fn1F3D_0006 — Software timer decrement |
| `1F3D:002F` | fn1F3D_002F — Check key pending |
| `1F3D:0086` | fn1F3D_0086 — Sprite rendering |
| `1F3D:00D5` | fn1F3D_00D5 — Display helper |
| `0800:0000` | fn0800_0000 — Main game loop (6-phase) |
| `0800:051B` | fn0800_051B — Main unit processing (5-phase) |
| `0800:2C50` | fn0800_2C50 — SPACE menu handler: 7 rows fresh (Return/Change/Inspect/Heal/Load/Save/Show); party story slot 0–3 non-FF inserts Allocate → 8 rows (window/menu geometry incremented; Load present in both) |
| `0800:218F` | fn0800_218F — Arrow key handler |
| `0800:240B` | fn0800_240B — Tile animation page swap |
| `0800:24C2` | fn0800_24C2 — Next animation frame |
| `0800:2A93` | fn0800_2A93 — World map tile renderer (64 tiles) |
| `0800:2DA8` | fn0800_2DA8 — Encounter-unit refresh/setup (unit-table text redraws + conditional 8-slot spawn; mode `param_2`: `0xB` one-shot gfx, `0xE` combat flag). NOT a tile renderer (corrected 2026-10-13) |
| `0800:231D` | fn0800_231D — Key dispatch |
| `0800:2A2B` | fn0800_2A2B — Wait-for-key loop |
| `0800:48B7` | fn0800_48B7 — `play_anm(index, mode)`: builds `"O<decimal>.ANM"`, consumes one raw RNG draw, gate with `DS:0xAC4[D35B]` masks (forced for index 0/2/6/>7, mode2), plays frames to window4 (8,8); BLD entry calls with mode 1 |
| `0800:1B8E` | fn0800_1B8E — Sub-dispatch |
| `0800:1A13` | fn0800_1A13 — State check |
| `0800:17BB` | fn0800_17BB — Movement dispatch high-level |
| `0800:186F` | fn0800_186F — Movement dispatch |
| `0800:191B` | fn0800_191B — Cursor snap |
| `0800:19DD` | fn0800_19DD — RNG-based attribute/2D6 generation |
| `0800:3D40` | fn0800_3D40 — World-map overhead/status overview (SPACE menu Show Overhead Map): sets [014C]=1, runs 3FAE + key loop, exit 3×3 unit-cell refresh (2DA8), restores cursor; no BTSTATS load |
| `0800:3FAE` | fn0800_3FAE — Overhead overview renderer: clear 1FBE, 3 bands×5 strips (104E/1F04), 3×3 map-cell blocks from DS:0x170 descriptors + 0A38/0A46/0A54/0A62, 24×40 fog-gated stamp pass via 275C, black bottom 8 rows + hint text 09F7/0A16, blink cursor; no BTSTATS load |
| `0800:3BD0` | fn0800_3BD0 — Settings menu (SPACE menu option 1; was mislabeled Party/equip). Options: movement rate→`[0x15A]`, combat speed→`[0x15E]`, sound toggle `[0x15C]`, outtakes→`D35B`, quit. See `engine/input-navigation.md` §SPACE menu |
| `0800:378D` | fn0800_378D — Inspect Character (roster/status) (SPACE menu item; was mislabeled Tech/repair) |
| `0800:32B3` | fn0800_32B3 — Load Game (SPACE menu item; was mislabeled Enter building) |
| `0800:35D3` | fn0800_35D3 — Save Game (SPACE menu item; was mislabeled Stock market) |
| `0800:4D57` | fn0800_4D57 — Allocate men in 'Mechs (SPACE menu item; was mislabeled Special dispatch) |
| `0800:4CAC` | fn0800_4CAC — Cleanup |
| `0800:45C2` | fn0800_45C2 — w4FBA read-only sub-function |
| `0800:50C8` | fn0800_50C8 — Outer loop, initializes w4FBA to mode 0 |
| `0800:4DC7` | fn0800_4DC7 — Continue main menu |
| `0800:19F3` | fn0800_19F3 — RNG-sampled subcode generator |
| `0800:28A2` | fn0800_28A2 — Display helper (sets render mode to 0x0A/0x01) |
| `0800:29F5` | fn0800_29F5 — Credit display update |
| `183B:000A` | fn183B_000A — Encounter initiator |
| `183B:28DB` | fn183B_28DB — Scan active extended slots 12–23, run 30-step path trace via `1631:0006`, restore cursor via `2AA3` (returns nonzero if active extended unit) |
| `183B:193B` | fn183B_193B — Compute/store unit movement path advances into slot's `40B4` row (clears row to 2, walks `32C6` 0x30-byte record, calls LoS `0971` + `1631:0006`, decrements `[3770]` budget) |
| `183B:1774` | fn183B_1774 — Unit panel/route drawer: slot width class (3 for 0–3/12–15, 1 otherwise), `2B87` block, `22BC`/`2474` movement budget, `193B` path, replays `40B4` pairs from (26,12) as glyphs via table `3B06` |
| `183B:2B87` | fn183B_2B87 — Block-fill/invert primitive (x,y cell coords, width cells, colour; 8 scanlines; EGA write-mode-2 GC3=18h, mode-3 B782 nibble duplicate) |
| `1467:0D7E` | fn1467_0D7E — Clear all 24×24 bytes at `[55D8]:40B4` to 0 (called from `1AE8:0C3C`; path array clear, NOT fog) |
| `0D27:0044` | fn0D27_0044 — Action menu handler (segment 0D27) |
| `0DAB:0D3D` | fn0DAB_0D3D — Encounter population |
| `1467:0002` | fn1467_0002 — Trigger action / rebuild mode |
| `1431:0091` | fn1431_0091 — Map tile render |
| `1431:000A` | fn1431_000A — Star map (SPACE menu option 3) |
| `135D:0004` | fn135D_0004 — **endgame Star League cache room reveal only** (called from `0FDC:018C/01B7` when BLD arg `0x14` ENTRANCE and `D342!=0`; also load path `0800:32B3` for that reveal): story 0..3 byte0→saved 3248/clear, C620 zero, cursor C06/C07E, 00D1/28CC(2), block grid D0, `2DA8(4,0x0E)`, STARLEAG.ICN→`0260`→A400 (`w3988=2`), `1DA8/1314/18EF/06C3`, wait 0x3C, `0AB6(C03,97D,FFFF)`, C620=8, recursive `0FDC:0008(17)` INSTRUCT, `0AB6(i,0,0)` for D34F[0..A]. 12 more funcs in segment (01E9/0288/02A8/02D2/0327/03AA/04AB/055A/079C/0913/0980/0AB6); no DISP/LOAD/INIT/CLEAR dispatch exists; 0AB6/D118/3248 identities partially OPEN |
| `1543:0CDE` | fn1543_0CDE — Numeric keypad input |
| `204B` | Segment for SoundBlaster/PC Speaker interrupt handler |
| `094C:0008` | unknown_094C_0008_094C8 — BLD index translation |
| `094C:17B9` | unknown_094C_17B9_0AC79 — BLD index translation |
| `207F:0BC0` | fn207F_0BC0 — RNG (same algorithm, segment 207F) |
| `207F:2FDC` | fn207F_2FDC — MS C 5.x alloca/stack probe (`__chkstk`); adjusts SP or calls stack-overflow vector [5330] |
| `207F:18EF` | fn207F_18EF — Screen refresh (13 rows × 13 tiles + half-width side byte) |
| `207F:1CB8` | fn207F_1CB8 — Full border draw |
| `207F:1D3A` | fn207F_1D3A — Narrow border draw |
| `207F:245C` | fn207F_245C — Text overlay border |
| `207F:24D7` | fn207F_24D7 — Core EGA framebuffer blitter (4 cases) |
| `207F:275C` | fn207F_275C — 8×8 cell/pattern stamper `(srcOff,srcSeg,cellX,cellY)`; 4 adapter formats (CGA 2bpp bank / EGA 4-plane GC map-mask / MCGA nibble-expand ×8 / Tandy B800) for window frames and stats cells |
| `207F:158C` | fn207F_158C — Move cursor UP |
| `207F:163B` | fn207F_163B — Move cursor DOWN |
| `207F:16E3` | fn207F_16E3 — Move cursor LEFT |
| `207F:17C5` | fn207F_17C5 — Move cursor RIGHT |
| `207F:1314` | fn207F_1314 — Set cursor position |
| `207F:1DF8` | fn207F_1DF8 — Calculate tile index from cursor |
| — | `fn207F_1B80` does **not** exist (older misattribution; no standalone viewport-config function) |
| `207F:1A97` | fn207F_1A97 — Apply clipping to coordinates |
| `207F:28A8` | fn207F_28A8 — 128-byte memcpy for tile animation |
| `207F:28EB` | fn207F_28EB — Tile blit to framebuffer |
| `207F:1AA8` | fn207F_1AA8 — Partial tile write |
| `207F:1ACE` | fn207F_1ACE — Full tile + left edge write |
| `207F:1AF4` | fn207F_1AF4 — Full tile write |
| `207F:1DA8` | fn207F_1DA8 — Tile render under cursor |
| `207F:3BB6` | fn207F_3BB6 — Display helper |
| `207F:3BD2` | fn207F_3BD2 — Format credits display |
| `207F:3D1C/3D44/3D6C` | fn207F_3D1C/3D44/3D6C — Stock price update |
| `207F:2209` | fn207F_2209 — Font blitter (mode 0) |
| `207F:21A8` | fn207F_21A8 — Font blitter (mode 1) |
| `207F:2251` | fn207F_2251 — Font blitter (mode 2) |
| `207F:22A5` | fn207F_22A5 — Font blitter (mode 3) |
| `207F:1FBE` | fn207F_1FBE — Screen clear |
| `207F:104E` | fn207F_104E — Tile-attribute lookup (`DS=0x246C`; `bx=[bp+6]−0x11`, byte from table `DS:0xB0B` → `246C:0x2D3`; Reko `UNBTECH_207F.asm:2740`). General tile helper used e.g. by the `3FAE` map branch — not a BTSTATS renderer (corrected 2026-10-13; note `FUN_19b8_104e` at REA `0x1ABCE` is a *different* routine — a unit-init — sharing only the offset) |
| `207F:0A9F` | fn207F_0A9F — Text-mode tile addressing |

### Combat Functions (by Ghidra name)

| Function | Segment:Offset | Linear Address | Description |
|----------|---------------|----------------|-------------|
| `ghidra_guess_1000_458C_1458C` | `1000:458C` | `0x1458C` | Combat handler entry |
| `ghidra_guess_1000_0934_10934` | `1000:0934` | `0x10934` | Unit state check / targeting (returns 0-3) |
| `ghidra_guess_1000_0AB2_10AB2` | `1000:0AB2` | `0x10AB2` | AI target selection (n-th valid target from preference table) |
| `ghidra_guess_1000_160E_1160E` | `1000:160E` | `0x1160E` | LoS/fire validation (ray-cast) |
| `ghidra_guess_1000_05C5_105C5` | `1000:05C5` | `0x105C5` | LoS/range check |
| `0FAE:0C63` (old label `1000:0673`/`07D2`) | `1000:0673` | `0x10673` | Heat dissipation (end-of-round; verified 2026-12-17) |
| `ghidra_guess_1000_1554_11554` | `1000:1554` | `0x11554` | Skill modifier (popcount of low 3 bits) |
| `ghidra_guess_0000_30DD_030DD` | `0000:30DD` | `0x30DD` | 2D6 roll generator |
| `ghidra_guess_0000_30F3_030F3` | `0000:30F3` | `0x30F3` | Single D6 roll |
| `ghidra_guess_0000_2EBB_02EBB` | `0000:2EBB` | `0x02EBB` | Coordinate utility |
| `ghidra_guess_0000_2F6F_02F6F` | `0000:2F6F` | `0x02F6F` | 8-direction angle calculation |
| `unknown_19EF_0971_1A861` | `19EF:0971` | `0x1A861` | Movement phase — direction calculation |
| `unknown_19EF_0BC0_1AAB0` | `19EF:0BC0` | `0x1AAB0` | 3-byte rotate-through-carry RNG (no LFSR taps) |
| `unknown_19EF_1886_1B776` | `19EF:1886` | `0x1B776` | Fire phase (9 body part/weapon mount pairs) |
| `unknown_19EF_11BB_1B0AB` | `19EF:11BB` | `0x1B0AB` | Grid adjacency / critical hit transfer |
| `unknown_19EF_12BA_1B1AA` | `19EF:12BA` | `0x1B1AA` | Helper: grid adjacency |
| `unknown_19EF_12F2_1B1E2` | `19EF:12F2` | `0x1B1E2` | Helper: grid adjacency |
| `unknown_19EF_12D9_1B1C9` | `19EF:12D9` | `0x1B1C9` | Helper: grid adjacency |
| `unknown_19EF_18EF_1B7DF` | `19EF:18EF` | `0x1B7DF` | Damage application |
| `unknown_19EF_1DF8_1BCE8` | `19EF:1DF8` | `0x1BCE8` | Post-fire cleanup |
| `split_1000_A8C6_1A8C6` | `1000:A8C6` | `0x1A8C6` | Binary search refinement for movement direction |
| `fcn.00012e8c` | `12E8:07D9…` (link `0x12E8C`–`0x14147`, 4795 B; runtime CS `0x1465`) | live `0x14E29`–`0x15917` | Per-shot fire routine: TN buildup → Path A/B dispatch → E-site early roll+compare → 0971 hitloc roll → kick override → `0x81` silent exit → cluster gate → 0A47 tohit compare → damage loop → exit. Full site/breakpoint map: §33 |
| `19DD` (2D6 roller) | `017D:19DD` (file `0x4DDD`) | live `0x31AD` | `die+die` via `19F3`; attested funnel for every observed in-battle 2D6 roll (`Q/R/C/E` sites all `lcall` here). Trap entry + read `SS:SP` retaddr to attribute the caller (see §33 R-trail method) |

---

## 2. COMBAT DATA — REGISTER-RELATIVE / STACK VARIABLES

| Address/Symbol | Type | Purpose |
|----------------|------|---------|
| `[BP-0x78]` | 24-byte array | Per-unit combatant state (zero-initialized) |
| `[BP-0x28]` | uint16 | Unit slot iterator (0..0x17, max 24) |
| `[BP-0x42]` | uint16 | Combat stage/phases sub-counter (0..0xB..0xC) |
| `[BP-0x30]` | uint16 | To-hit target number (TN) accumulator |
| `[BP-0x60]` | uint16 | Hit location / damage variance |
| `[BP-0x56]` | uint16 | Hit flag (0/1) |
| `[BP-0x2]` | uint16 | AI match counter (used in target selection) |
| `[BP-0x8]` | uint16 | AI result register (target_id or 0xFF) |
| `[BP-0x4]` | uint16 | AI property offset iterator (initial 0x33) |
| `[BP+0x6]` | stack param | Movement: Source X, Targeting: Unit ID |
| `[BP+0x8]` | stack param | Movement: Source Y, Targeting: param/weapon, AI: stage_counter |
| `[BP+0xA]` | stack param | Movement: Dest X, Targeting: target_x |
| `[BP+0xC]` | stack param | Movement: Dest Y, Targeting: target_y |

> The rows above describe the generic combat handler (`ghidra_guess_1000_458C`). The
> per-shot fire routine (`fcn.00012e8c`, §33) reuses several slots with narrower,
> live-verified meanings — do NOT merge the two tables:
>
> | Address/Symbol | Type | Purpose in `fcn.00012e8c` (verified live 2026-12-15/16, dr5–dr8) |
> |----------------|------|------------------------------------------------------------------|
> | `[BP-0x30]` | uint16 | TN accumulator; compared as `cmp ax,[bp-0x30]` at link `0x138C7` (live `0x15097`, the A-trip) |
> | `[BP-0x28]` | uint16 | TARGET combat slot (verified: damage lands on story slot mapped from this value on 40+ paired shots; observed values `0/1/12/13` = our mechs/enemy mechs, `17/19` = enemy infantry, `5` = dismounted-Rex hypothesis (see §12 note + gap 15) |
> | `[BP-0x48]` | uint16 | Weapon index (verified: `SI = 0x11 × [BP-0x48]` set at link `0x13607`/`0x13871`; the `0x81` test reads `es:[si+0x2EE4]`, the cluster gate reads `+0x2EE4` col) |
> | `[BP-0x54]` | uint16 | Hitloc table row (from `ES:[...+0x2D11]`, multiplied by `0x0B` into the `0x2E40` lookup) |
> | `[BP-0x60]` | uint16 | Hitloc story code `0x11`–`0x1B` = damaged armor idx + `0x11` (verified every shot incl. struct-only/depleted hits; transcript names: `0x11`=LA, `0x12`=LT, `0x15`=CT; remainder of the row→name map unmapped) |
> | `[BP-0x7C]` | uint16 | Per-shot damage/cluster counter (decremented in the ammo loop and the `0x139C3` damage loop) |
> | `SI` at `0x14FC1` | uint16 | Firer combat slot × `0x7D` (verified: 0=Jason, 125=Rex, 1500/1625=enemy mechs; infantry firers unmapped — SI=136/68 were observed only at the E-site, where SI already holds weapon×0x11) |
> | `SI` at `0x15097`/`0x14E29` | uint16 | Weapon index × `0x11` (verified: SL255/ML272/LL289/MGm391/SRM6-527/SRM2-493/Kick544; set at link `0x13607`/`0x13871`) |

---

## 3. UNIT POSITION / STATUS ARRAYS

| Address | Type | Stride | Elements | Purpose |
|---------|------|--------|----------|---------|
| `ES:[ID*2 + 0x4004]` | uint16 | 2 | 24+ | Unit X coordinate (segment from DS:0x5590/0x5592) |
| `ES:[ID*2 + 0x4036]` | uint16 | 2 | 24+ | Unit Y coordinate |
| `ES:[ID*2 + 0x406A]` | uint16 | 2 | 24+ | Unit status (0=dead/inactive) |
| `ES:[0x40B4 + slot*0x18]` | byte×24 | per-unit | 24 | Movement path row: 12 signed `(dx,dy)` pairs; `0x02`=empty; not fog |
| `ES:[0x40B5 + slot*0x18]` | byte×24 | per-unit | 24 | Second byte of first `(dx,dy)` pair in the same row |
| `ES:[BX + 0x92]` | byte | — | — | Player unit heat pool |
| `ES:[BX + 0x8A]` | byte | — | — | Enemy unit heat pool |
| `ES:[BX + 0x6E]` | byte | — | — | Player heat penalty accumulator |
| `ES:[BX + 0x66]` | byte | — | — | Enemy heat penalty register |
| `ES:[SI + 0xD576]` | byte | — | — | Extra heat penalty counter |

> **Combat→story slot map (verified live 2026-12-15/16, dr5–dr8: `[BP-0x28]` target slot vs
> damaged story slot on 100+ paired shots + prologue cross-checks).** Combat slots `0/1`
> are our mechs (story slots `0/1` — Jason/Rex); combat slots `12/13` are the enemy mechs
> (story slots `4/5`); combat slots `17/19`
> observed as anti-infantry targets (story slots unmapped — enemy infantry records have
> no known address; our-side infantry damage lands in C614 pilot records, see §12 note).
> Combat slot `5` was observed as the target of enemy fire on foot-Rex (prologue
> `An enemy human uses a ShortBow on Rex`, B28=5, C614 damage follows) — this reads as
> Rex's dismounted slot, but the mount question is open (see §12 note). Full roster
> naming rules: [`../combat-system.md`](../combat-system.md) §22 (roster subsection).

---

## 4. CURSOR / TARGET POSITION

| Address | Segment Source | Type | Purpose |
|---------|----------------|------|---------|
| `ES:[0xA44B]` / `tA44B` | DS:0x5582 → A44B | uint16 | Cursor/target X coordinate |
| `ES:[0xA44D]` / `tA44D` | DS:0x5584 → A44D | uint16 | Cursor/target Y coordinate |
| `tA44B` at segment `0x569E` offset `+0x0131` | — | uint16 | Cursor X (low byte=pixel column, high byte=sub-pixel / grid flags) |
| `tA44D` at segment `0x569E` offset `+0x012F` | — | uint16 | Cursor Y (low byte=row, high byte=flags) |

---

## 5. WEAPON DATA TABLE (stride 17 = 0x11, base `DS:0x2ED8`)

> ✅ **Corrected 2026-09-29 (WIP C5).** Table base is `0x2ED8`; `[0x5652]` is the data segment itself,
> so `0x2EE4` = record `+0x0C`. Full decode: [`../combat-system.md`](../combat-system.md) §21 §4.

| Field | Record Offset | Abs | Type | Description |
|-------|---------------|-----|------|-------------|
| Name | `+0x00` | `0x2ED8` | 10 bytes ASCII | Weapon name, null-padded |
| _(unused)_ | `+0x0A` | `0x2EE2` | uint8 | always 0, never read |
| Damage | `+0x0B` | `0x2EE3` | uint8 | Damage (per-missile for cluster) |
| Class/cluster | `+0x0C` | `0x2EE4` | uint8 | bit 7 = personal weapon; bits 6-0 = cluster column (1 = single-shot) |
| Heat / min range | `+0x0D` | `0x2EE5` | uint8 | low nibble = heat per shot; high nibble = minimum range |
| Range bands | `+0x0E` | `0x2EE6` | uint8 | bits 7-5 = short, bits 4-0 = medium |
| Long range | `+0x0F` | `0x2EE7` | uint8 | maximum/long range |
| Skill | `+0x10` | `0x2EE8` | uint8 | Skill class (0=B&Blades, 1=Pistol, 2=Rifle, 3=Gunnery, 4=Kick) |

### Weapon Definition Table Access

| Address | Type | Purpose |
|---------|------|---------|
| `DS:0x2ED8` (via `DS:[0x5652]`) | byte (stride 0x11) | Weapon definition table base |
| `DS:[BX + 0x2EE4]` | byte | Class/cluster byte: bit 7 = personal weapon, bits 6-0 = cluster column |
| `DS:[BX + 0x2EE5]` | byte | Low nibble `& 0x0F` = heat per shot; high nibble = minimum range |
| `DS:[BX + 0x2EE6]` | byte | Range bands (bits 7-5 short, bits 4-0 medium) |
| `DS:[BX + 0x2EE7]` | byte | Long range |
| `DS:[BX + 0x2EE3]` | byte | Damage (per-missile for cluster: 0x01=LRM, 0x02=SRM) |
| `DS:[SI + 0x2EE8]` | byte | Skill class (indexes the pilot's skill in `C618`) |
| `DS:[index + 0x2E43]` | byte | Hit location modifier (2-entry table) |

### Ammo Decrement Targets

| Address | Formula | Type | Purpose |
|---------|---------|------|---------|
| `0x2A02:C74B + unit_id * 0x7D + stage_counter` | player units 0-3 | byte | Player ammo decrement (stage_counter=0..0xA) |
| `0x2A02:C363 + unit_id * 0x7D + stage_counter` | enemy mechs 12-15 | byte | Enemy mech ammo decrement |
| `0x2A02:C5D4 + unit_id * 0x11 + weapon_type_field` | enemy infantry 4-11 | byte | Burst counter (capped at 4) |
| `DS:[0x5648]→[BX+0xD358]` | — | byte | Enemy shot counter |
| `[BX+0xD360]` | — | byte | Enemy weapon type |

### Cluster Weapons

| Address | Type | Purpose |
|---------|------|---------|
| `DS:[0x566C]→0x2E5E` | byte table | Cluster hits table (7-byte stride, 11 rows, columns 0-6) |
| `roll_2d6 * 7 + shots_byte` | formula | Index into cluster table |

---

## 6. MOVEMENT & LOS DIRECTION TABLES (8 × word16, DS segment)

| Address | Reko Name | Type | Content / Purpose |
|---------|-----------|------|-------------------|
| `DS:0x238` | — | uint16 | Movement source X (stored from stack) |
| `DS:0x23A` | — | uint16 | Movement source Y |
| `DS:0x23C` | — | uint16 | Movement dest X |
| `DS:0x23E` | — | uint16 | Movement dest Y |
| `DS:[BX + 0x240]` | — | uint16[] | Direction lookup table (indexed by DX nibble) |
| `DS:a328A` (0x328A) | `a328A[]` | 8 × word16 | X-coordinate delta per 8-direction |
| `DS:a329A` (0x329A) | `a329A[]` | 8 × word16 | Y-coordinate delta per 8-direction |
| `DS:a32AA` (0x32AA) | `a32AA[]` | 8 × word16 | X sub-pixel carry correction |
| `DS:a32BA` (0x32BA) | `a32BA[]` | 8 × word16 | Y sub-pixel carry correction |
| `DS:a32CA` (0x32CA) | `a32CA[]` | 8 × int16 | Extra map index advance for Y diagonal |
| `DS:0x311A`-`0x313A` | — | — | 8-direction delta tables for fn1631_0006 |

---

## 7. TILE PROPERTY TABLES

| Address | Type | Stride | Purpose |
|---------|------|--------|---------|
| `DS:[0x55DC]→0x32C6` | byte | 0x30 (48) per unit slot | **Per-unit order/action queue** (24 slots ×12 ×4-byte entries; NOT terrain). Entry0 byte0 = movement mode: `0xFF` stationary/no-move, `0x00` Walk, `0x01` Run, `0x02` Jump (`3506`=row12 base; `32DE`/`351E`=row byte+0x18) |
| `+0x00` (`b32C6`) | byte | — | Order entry 0 mode byte (stationary FF/Walk0/Run1/Jump2); attacker TN `sign_extend(byte)+1` = 0/1/2/3; heat base uses same byte+1 |
| `+0x01` (`b32C7`) | byte | — | Packed target-coordinate high (from `(X&0x0F00 | Y&0xF000)>>8`) |
| `+0x02` (`b32C8`) | byte | — | Packed target X low (`X&0x7F`) |
| `+0x03` (`b32C9`) | byte | — | Packed target Y low (`Y&0x7F`) |
| `DS:[0x5654]→0x32C6` | byte | 0x30 | Same order queue, alternate segment access (TN/heat readers) |
| `DS:[0x5588]→[index+0x7AD]` | byte | 1 | LoS blocking / tile property per tile |
| `seg 246C +0x7AD[tile_index]` | byte | 1 | Tile blocking strength for rendering/visibility |
| `DS:[0x558A]→t0150` | byte | — | Skill gate threshold (global) |
| `ES:[BX + 0x2D1A]` | byte | 13 | **Target movement TN modifier** table (`00 00 00 01 01 02 02 03 03 03 04 04 04` indexed by target accepted-step count 0..12; `ES=[0x5656]`; NOT terrain) |
| `DS:(0x32C6)` at segment [0x5460] | byte | 16 (translation) | BLD index translation table loaded from MTP header |
| `[0x5460]:0x4602` | byte[16] | — | Building slot→index table; live selector → seg **`0x2A0F`** (**not** `0x3092`) |

---

## 8. SEGMENT POINTERS (DS:Offset → Memory)

| DS Offset | Field Name | Points To | Purpose |
|-----------|------------|-----------|---------|
| `DS:0x5582` | `ptr5582` | `→A44B` | Cursor/attacker X |
| `DS:0x5584` | `ptr5584` | `→A44D` | Cursor/attacker Y |
| `DS:0x5586` | `ptr5586` | `→09ED` | Map tile data base pointer |
| `DS:0x5588` | `ptr5588` | `→[index+0x7AD]` | Tile blocking property |
| `DS:0x558A` | `ptr558A` | `→0150` | Skill gate threshold |
| `DS:0x558E` | `ptr558E` | `→aC744[]` | Story state segment (Eq_107947 array) |
| `DS:0x5590` | `ptr5590` | `→0x4004` | Unit X positions base |
| `DS:0x5592` | `ptr5592` | `→0x4036` | Unit Y positions base |
| `DS:0x559C` | `ptr559C` | `→E48E` | Combat-in-progress flag |
| `DS:0x55A6` | `ptr55A6` | `→[SI+0x92]` | Heat pool segment |
| `DS:0x5598` | `ptr5598` | `→[SI+0x6E]` | Heat penalty segment |
| `DS:0x5652` | `ptr5652` | `→0x2ED8` | Weapon **definition** table (data segment; `0x2EE4` = record `+0x0C`) |
| `DS:0x5658` | `ptr5658` | `→[BX+0x92]/[BX+0x8A]` | Heat accumulator segment |
| `DS:0x5654` | `ptr5654` | `→0x32C6` | Order-queue mode reader base (attacker movement TN/heat) |
| `DS:0x55D8` | `ptr55D8` | `→0x40B4` | Per-unit path-step rows (24 slots × 24 bytes; 0x41D4 = slots 12–23; NOT fog) |
| `DS:0x55DC` | `ptr55DC` | `→0x32C6` | Order-queue writer/reader segment (`0x32C6`, 24 slots ×0x30) |
| `DS:0x566C` | `ptr566C` | `→0x2E5E` | Cluster hits table |
| `DS:0x5630` | `ptr5630` | `→[0x14A]` | Guard for dissipation call |
| `DS:0x5648` | `ptr5648` | `→[BX+0xD358]` | Enemy shot counter |
| `DS:0x5434` | `ptr5434` | `→0x2CF4` | Weapon definition data for infantry |
| `DS:0x5436` | `ptr5436` | `→0x2DF8` | Enemy mech template table (3 entries) |
| `DS:0x5460` | `ptr5460` | `→0x2A0F` | selector for the building slot→index table at `+0x4602` (16 bytes) |
| `DS:0x55D4` | `ptr55D4` | `→bC620` | Special encounter flag |
| `DS:0x5582`-`0x559C` | various | — | LS segment pointers for LoS checks |
| `DS:0x569E` | `ptr569E` | selector word | Holds game-state segment `0x2A0F` |
| `DS:0x53A0` | `ptr53A0` | selector word | Holds UI/viewport segment `0x3858` (where `w4FBA` lives at `+0x4FBA`); `53A2→1DE9`, `53A4/53A6→2A0F`, `5408→3858` |

---

## 9. GAME STATE VARIABLES (by name)

### World Map / Encounter State

| Name | Address | Type | Purpose |
|------|---------|------|---------|
| `bD310` | `0xD310` | byte | Invasion flag (`D30C[4]`; set by `0FDC:0629` grading when `3772` armed; gates encounter roll/economy; pristine 0 = no random encounters) |
| `bD330` | `0xD330` | byte | Encounter probability mask (`0x1F`=1/32, `0x7F`=1/128) |
| `bD346` | `0xD346` | byte | Star map / alternate view flag |
| `bD335` | `0xD335` | byte | Timer byte; decremented `0800:0224` but not tested by world encounter gate (M3.1); hospital/other roles |
| `bD343` | `0xD343` | byte | Timer cascade part 1 (citadel attack trigger) |
| `bD344` | `0xD344` | byte | Timer cascade part 2 |
| `bD345` | `0xD345` | byte | Timer cascade part 3 |
| `bD329` | `0xD329` | byte | UI timer |
| `bD320` | `0xD320` | byte | Generic timer |
| `bD321` | `0xD321` | byte | Generic timer |
| `bD322` | `0xD322` | byte | Generic timer |
| `bD323` | `0xD323` | byte | Economy/production timer (3-day cycle) |
| `bD33D` | `0xD33D` | byte | Visibility/update guard flag (old "fog update" label) |
| `bD30E` | `0xD30E` | byte | Building entry variant flag |
| `bD334` | `0xD334` | byte | Post-dispatch flag (case 0x28) |
| `b37FE` / `w37FE` | — | uint16 | Primary text colour word (default 0x0F; live `0x2A0F:37FE=0x000F`); companion `0x377E` secondary colour. Not a mode flag or encounter count |
| `t3770` | — | uint16 | Search step range (0x1E = 30) |
| `w3938` | — | uint16 | Key wait state gate |
| `t458E`/`t4590` | — | uint16 | Movement offset deltas (LoS stepping output) |
| `t400C`/`t403E` | — | uint16 | Location offset for encounter positioning |

### Story State Flags

| Name | Address | Type | Purpose |
|------|---------|------|---------|
| `bD450` | `0xD450` | byte | Training complete marker (0/1) |
| `bD451` | `0xD451` | byte | Milestone marker (0/1) |
| `bD456` | `0xD456` | byte | Unit ID incrementing counter |
| `bD55E` | `0xD55E` | byte | `aD55E[0]` story-slot context base (party layer uses `D562[0]=aD55E[4]`; see Unit/Story offset table) |
| `bD31A` | `0xD31A` | byte | State variable / story slot index |
| `bD31B` | `0xD31B` | byte | Equipment slot 5 flag |
| `bD31C` | `0xD31C` | byte | Count result (story/uppercase slots) |
| `bD325` | `0xD325` | byte | Equip consistency mismatch flag |
| `bD326` | `0xD326` | byte | Garage service table index |
| `bD32B` | `0xD32B` | byte | Copied slot flag |
| `bD331` | `0xD331` | byte | Unit slot index |
| `bD332` | `0xD332` | byte | Room handler gate |
| `w0152` | `0x0152` | uint16 | Game loop exit flag (0=running) |
| `w014A` | `0x014A` | uint16 | Main-loop world-render gate (nonzero=render map; zero=BLD/text phase) |
| `w01A8` | `0x01A8` | uint16 | BLD force processing flag |
| `w4FBA` | `0x3858:0x4FBA` | uint16 | Boot adapter index (0=CGA, 1=Tandy, 2=EGA/VGA, 3=MCGA) — written only at boot; live EGA=2 |
| `wE484` | — | uint16 | Story action complete flag (set by property 0x20 when cap reached) |
| `wD55C` | — | uint16 | Text processing break flag |
| `w3988` | — | uint16 | Tile/location graphics load state (0 normal = animation swap allowed; 1/2/3 load phases; live map 0) |
| `w5800` | — | uint16 | Animation page counter (0→1→2→0 cycles), advanced by 0800:240B once per active render spin; idle spins gated by main-loop `[bp-0x1A]` reload 0x0A with 11 no-key retraces (~157 ms min; key immediate) |
| `0x57FE` | — | uint16 | Animation frame counter (wraps at 3); 24C2 called when prior value==2, then reset 0; same active-spin cadence as 240B (24C2 every 3rd spin) |
| `0x315A` | — | uint16 | Shared 1631:0006 / 24C2 step stall timer (initial `0x0064`; decrement on flag!=0, reload `0x1E` on expiry) |
| `0x315C` | — | uint8 | Step parity toggled by bit8 on 0x315A expiry (`turn_tab` row select) |
| `wArg06` | — | uint16 | Variable function parameter |
| `wArg04` | — | uint16 | Variable function parameter |

### General State Array

| Name | Address | Type | Purpose |
|------|---------|------|---------|
| `D30C` | `0xD30C` | byte[256] | Generic state array (day-to-day: shop, quest, party, flags) |

### Economy / Credits

| Name | Address | Type | Purpose |
|------|---------|------|---------|
| `tD370` | `0xD370` | uint16 | Credits low word |
| `tD372` | `0xD372` | uint16 | Credits high word |
| `wD390`/`wD392` | — | uint16[] | Stock value arrays (stride 0x1A = 26 bytes) |
| `wD394`/`wD396` | — | uint16[] | Alternate stock fields |
| `0x4024`/`0x4056` | — | uint16[] | Same memory as `4004/4036[0x10..0x17]` (saved positions/NPC current view); `4014/4046` = `4004/4036[8..15]` |
| `0x4564`/`0x4572` | — | — | Stock value source tables |
| `0x4596`/`0x45A4` | — | — | Stock value source tables |

### Combat Per-Unit Path-Step Rows (NOT fog)

| Address | Type | Size | Purpose |
|---------|------|------|---------|
| `DS:[0x55D8]→0x40B4` | byte | 576 (24×24) | Slots 0–23, row stride 0x18; 12 signed `(dx,dy)` path-step pairs per slot; `0x02`=empty sentinel; init 0x02 in `183B:000A`; written by `183B:193B`; read by `183B:1774`/`1AE8:1037`; zeroed by `1467:0D7E` |
| `DS:[0x55D8]→0x41D4` | byte | — | Slots 12–23 of the same array (offset +0x120), not a second grid; no combat fog grid exists |
| `0xCB0C` | bit-packed | — | World map visibility bits (128×128 bit grid) |
| `0xCAFC`/`0xCB1C` | — | — | Additional fog/visibility grids |

---

## 10. RNG STATE

| Address | Type | Size | Purpose |
|---------|------|------|---------|
| `384B:4FC0` | byte | 3 bytes | RNG state byte 0 (S0) |
| `384B:4FC1` | byte | 3 bytes | RNG state byte 1 (S1) |
| `384B:4FC2` | byte | 3 bytes | RNG state byte 2 (S2) |
| `3EDB:4FC0` | byte | 3 bytes | Same RNG state (aliased segment) |
| `DS = 0x1DDC` | segment | — | DS value for RNG access in segment 19EF |

---

## 11. STORY STATE DATA STRUCTURE (Eq_107947, stride 0x7D = 125 bytes)

Array `aC744[]` at segment pointed by `DS:0x558E`. Base `0xC724` for slot 0.

| Offset | Field | Type | Purpose |
|--------|-------|------|---------|
| `+0x00` | `b0000` | byte | Generic per-story status (cleared by property 0x20 completion) |
| `+0x04` | `b0004` | byte | Nibble-packed flag field (inventory/equipment) |
| `+0x05` | `b0005` | byte | Nibble-packed flag field |
| `+0x06` | `b0006` | byte | Timing/counter nibble |
| `+0x1F` | `b001F` | byte | Story state / property gate |
| `+0x20` | `b0020` | byte | Story state / property gate |
| `+0x24` | `b0024` | byte | Skill property (popcount low 3 bits → 0-3) |
| `+0x25` | `b0025` | byte | Skill property (popcount low 3 bits → 0-3) |
| `+0x27` | Ammo[0] | byte | First current ammo bin (offset within mech struct) |
| `+0x30` | WalkMove | uint16 | Walk movement points |
| `+0x31` | JumpMove | uint16 | Jump movement points |
| `+0x33`-`0x55` | Target pref. table | byte[35] | AI target preference sequence |
| `+0x55` | `b0055` | byte | Counter for property 0x20 major steps (capped at 3) |
| `+0x56` | `b0056` | byte | Counter for property 0x20 minor steps (capped at 2) |
| `+0x57` | `b0057` | byte | Story state (0=Training, 1=Citadel Attacked, 2=Post-Attack) |
| `+0x58` | `b0058` | byte | One-shot latch/marker for property 0x1F |
| `+0x69` | `b0069` | byte | Upper nibble comparison target for `b0024` |
| `+0x6A` | `b006A` | byte | Upper nibble comparison target for `b0025` |
| `+0x75` | `b0075` | byte | Encounter/combat state |
| `+0x76` | `b0076` | byte | Encounter/combat state |
| `+0x79` | `b0079` | byte | Primary unit slot index (0xFF=unassigned) |
| `+0x7A` | `b007A` | byte | Secondary unit slot index (0xFF=unassigned) |
| `+0x7B` | Mech ID | byte | Mech type ID (e.g., 0x00=Locust, 0xC8=Chameleon) |
| `0xC724 + unitID * 0x7D` | — | — | Story state byte read for skill modifiers |
| `0xC79B` (= `0xC724 + 0x77`) | — | byte | Story state penalty check (citadel attacked = 0 → +2 TN) |
| `0xC530[slot * 0x7D]` | Guard byte | byte | Template occupancy check (`!= ~0x00`) |
| `D566[slot]` | — | byte | Post-copy template flag (0x00 or 0x92) |
| `bC61F[1][slot]` | — | byte | Infantry weapon class |
| `C618[slot][0..6]` | — | byte[7] | Infantry random item types 0-3 |

### Mech Data Layout (125 bytes, within story slot array)

> **Moved to the single canonical table:** see [Mech Data Format](#mech-data-format-125-bytes-each-stride-07d)
> above. Do not duplicate the layout here.

---

## 12. UNIT SLOT DATA STRUCTURE (aC614[], stride 17 = 0x11, 16 entries; active BLD loops 8)

| Offset | Field | Type | Purpose |
|--------|-------|------|---------|
| `+0x00` | `b0000` | byte | Unit type ID (0xFF=empty slot) |
| `+0x01` | `b0001` | byte | Generated attribute (from `fn0800_19DD`) |
| `+0x08` | `b0008` | byte | Derived attribute (= b0001 * 10, halved if slot≥4) |
| `+0x09` | `b0009` | byte | Another generated attribute |
| `+0x0C` | `b000C` | byte | Linked story slot index (0x08=unassigned) |
| `+0x0D` | `b000D` | byte | Supplementary attribute |
| `+0x0E` | `b000E` | byte | Supplementary attribute |
| `+0x0F` | `b000F` | byte | Supplementary attribute |

> **Live behaviour (verified 2026-12-16, dr8 — full-computer battle, 5-breakpoint trap).**
> C614 pilot records DO take damage: Rex's record (slot 1) went armour `0x28→0x25`,
> health `0x78→0x75` (`+0x0E`/`+0x0F` −3/−3) when hit by an enemy Shortbow E-run;
> post-battle wrap-up restored health (`→0x78`) but not armour (stayed `0x25`).
> Byte `+0x0C` transitioned `0x01→0x08` exactly when Rex's Rifle E-volley started and
> stayed `0x08` through post-battle (Jason slot 0 and slot 2 never moved off their
> boot values `0x01`/`0x08` respectively) — consistent with a mounted/on-foot flag
> (or story-link per the row above), but the meaning is UNRESOLVED.
> **Doc conflict flagged, not resolved:** this table's `+0x0C` ("linked story slot")
> and `+0x0D..+0x0F` ("supplementary") vs §`Infantry Character Format` above, which
> calls `+0x0C` "Unknown / unused" and `+0x0D/+0x0E/+0x0F` armour-type/value/health.
> The live damage lands exactly on `+0x0E/+0x0F`, supporting the Infantry-Format
> reading for those two bytes; the `+0x0C` transition fits either reading. Decisive
> test RUN 2026-12-16 (dr8 snaps, full 125-byte story slots): Rex's mech (story slot 1)
> was NOT destroyed — it keeps absorbing paired-shot damage through post-battle —
> but its actuator byte 0 goes `0xF5→0x05` and crit-zone byte `+0x33` goes `0x11→0x91`
> exactly across the q06→e00 window where siQ=125 paired ML fire stops (last at
> arrival 99) and E-run Rifle fire starts (arrival 185). Combined with the `+0x0C`
> `0x01→0x08` flip at the same boundary, the coherent reading is pilot dismount
> (mech keeps getting shot as an empty target; template switches to bare-name).
> Remaining alternative: template keyed purely on weapon class with no dismount
> (needs a reason paired ML fire stops while the mech and its ML arm — actuator
> bytes above — stay intact). Next decisive probe, if ever needed: pilot-location
> memory for Rex during an E-run, or a battle where the dismounted pilot is killed.

---

## 13. SHOP / INVENTORY DATA STRUCTURES (segment 0x569E, Eq_80552)

| Name | Type | Purpose |
|------|------|---------|
| `C618[0..2]` | uint16[3] | 3 item type numbers displayed in shop |
| `bD314` | byte | Selection cursor (0-2) |
| `bD315` | byte | Purchase success flag |
| `bD316` | byte | Discount/insurance flag for hospital |
| `bD317` | byte | Repair success flag |
| `bD318` | byte | Bulk quantity threshold (6 or 9, used in case 0x0B) |
| `bD31A` | byte | State variable for unit operations |
| `tD370` | uint16 | Credits low word |
| `tD372` | uint16 | Credits high word |
| `aD374[]` | uint32[] | Per-item-type player quantity array (stride 4) |
| `aD376[]` | uint16[] | Per-item-type player data array (stride 2) |

### Price / Cost Tables

| Address | Type | Purpose |
|---------|------|---------|
| `ds:0x4F26/0x4F28` | uint16[?] | Healing cost table (case 0x09) |
| `ds:0x4F44/0x4F46` | u32[11] | Weapon price table (case 0x0B): `2,10,100,10,20,35,40,80,250,1500,1500`; entry10 inferno at `DS:0x4F6C` (`0x05DC`/file 0x3F11C); entry11+ overlaps `0x4F6E` OPEN |
| `ds:0x4F6E` | uint16[?] | Garage service cost table (case 0x18) |
| `0x4DDB` | table | Equipment validation table (case 0x20) |

### Shop Case Reference

> Shop/dispatch case behaviour is canonical in [`../story/story-system.md`](../story/story-system.md) §17.11.

## 14. AMMO SLOT MAPPING

| Combat Unit | Story Slot | Ammo Address (base + id × stride + stage) | Stride | Type |
|-------------|------------|-------------------------------------------|--------|------|
| 0-3 | 0-3 | `0x2A02:C74B + id × 0x7D + stage` | 0x7D = 125 | byte |
| 4-11 | (separate) | `0x2A02:C5D4 + id × 0x11 + weapon_type` | 0x11 = 17 | byte (player-infantry burst counter, capped 4) |
| 12-15 | 4-7 | `0x2A02:C363 + id × 0x7D + stage` | 0x7D = 125 | byte |

### Base Addresses
| Address | Formula | Purpose |
|---------|---------|---------|
| `0xC724` | `0xC79B - 0x77` | Base of story slot array Eq_107947[0] |
| `0xC74B` | `0xC724 + 0x27` | Base for player ammo (offset +0x27 in story slot) |
| `0xC363` | `0xC724 + (0-8) × 125 + 0x27` = `0xC724 - 0x3C1` = `0xC74B − 8×0x7D` | Remapped base for enemy mech ammo (slots 4-7 at story `+0x27+stage`; verified 2026-12-18 v27: `add ax,0xC363` at file `0x16500`) |
| `0xC5D4` | — | Player-infantry burst counter base (combat slots 4-11) |

---

## 15. FIRE PHASE — 9 BODY PART PAIRS

> The damage-phase **behaviour** (9 body-part pairs, stride `0x40`) is canonical in
> [`../combat-system.md`](../combat-system.md) §7 (Damage Application Pipeline). This file keeps
> addresses only.

## 16. SAVE FILE LAYOUT

| Offset | Content | Size (bytes) | Type |
|--------|---------|-------------|------|
| `0x01`-`0x88` | Infantry characters 01-08 | 8 × 17 = 136 | 8 infantry characters |
| `0x89`-`0x110` | Enemy infantry 01-08 | 8 × 17 = 136 | 8 enemy infantry characters |
| `0x111`-`0x304` | Lance mechs 01-04 | 4 × 125 = 500 | 4 lance mech structs (story slots 0-3) |
| `0x305`-`0x4F8` | Enemy mechs 01-04 | 4 × 125 = 500 | 4 enemy mech structs (story slots 4-7) |
| `0x4F9` | Map visibility | 2048 | Bit-packed 128×128 world map visibility |
| `0xCF9` | Flags | — | CitadelMissionFlag, etc. |
| `0xD5D` | Finance | — | C-Bills + 3 stock values |
| `0xF45` | Position | — | PartyMapPositionX/Y |

---

## 17. BLD INTERPRETER — OPCODES (0xE4-0xFF)

> Opcode semantics are canonical in [`bld-bytecode.md`](bld-bytecode.md).

## 18. BLD TEXT CIPHER

> Cipher tables are canonical in [`bld-bytecode.md`](bld-bytecode.md).

## 19. RENDERING / GRAPHICS SYSTEM

> Rendering and viewport behaviour (framebuffer, `tB764`, screen layout, borders, 3-pass pipeline,
> world-map tile calculation, coordinate packing) is canonical in
> [`../engine/viewport.md`](../engine/viewport.md).

## 20. ENEMY TEMPLATES — MECH TABLE

> Mech combat data is canonical in [`../combat-system.md`](../combat-system.md) §20.

## 21. ENEMY ENCOUNTER DATA

> Encounter composition/positions are canonical in [`../combat-system.md`](../combat-system.md) §20
> and [`../world-map.md`](../world-map.md) §17.

## 22. BMP-RELATED ADDRESSES (from CONTEXT, in codebase)

| Address | Segment | Description |
|---------|---------|-------------|
| `3000:32C6` | — | Per-unit order/action queue base (24 slots ×0x30; `3506`=slot12; NOT terrain) |
| `3000:CC30` | — | .BLD filename list |
| `DS:0x4602` | `0x5460`→0x4602 | BLD index translation table (22 entries in CTX, 16-byte in doc) |
| `DS:[0x55D8]→0x40B4` | — | Per-unit path-step rows (24 slots × 24 B; NOT fog) |
| `DS:[0x55D8]→0x41D4` | — | Same array, slots 12–23 (offset +0x120) |
| `DS:[0x2A0F]→0x04F9` | — | World Map Visibility (2048 bytes, bit-packed 128×128; selector static `0x2892` + `0x17D`) |

---

## 23. MISCELLANEOUS ADDRESSES

| Address / Symbol | Type | Purpose |
|------------------|------|---------|
| `ES:0x14A` | uint16 | Guard for heat dissipation call (from segment DS:0x5630) |
| `0xA452`, `0xA454`, `0xA456` | uint16 | VGA drawing parameters (damage VFX) |
| `0x9ED` | address | Screen buffer position (damage coordinate conversion result) |
| `ES:0x0012` | uint8[] | Digit input array (max 7 digits, fn1543_0CDE) |
| `BTBORDER.CMP` | tileset | Border tiles (DS filename `DS:0x0CAE`; loaded via `fn1F3D_063B` → `3092:4614`, blitted to render seg link `246C:244B` — old "BTBORDER.TIL / 1A58 tile cache" claim retired 2026-12-11: no such file, no such segment in code) |
| `0x2A0F` segment | mech struct[] | Mechanized unit story slot array (aC724[0..7], stride 125); old `0x3092` label corrected (selector static `0x2892` + `0x17D`) |
| `0x54C8` segment | — | Template arrays (a01CC[] name strings, a01CA[] type strings) |
| `0x1A00` segment | — | Static mech definitions |
| `0x1A58` segment | — | RETIRED 2026-12-11 — no such tile cache; border tiles live in render seg (link `246C`, runtime `0x1DE9` observed) |
| `3EDB:32F0` | string | "They're trying to actually kill you!" text |
| `0xCC30` at segment 3000 | string[] | BLD filename list |
| `0x33FC` | BLD index | Encounter narration BLD script index |
| `0x569E` selector word | — | Holds game-state segment `0x2A0F` |
| `0x394C` | segment | BLD index translation handler segment |

---

## 24. KEY STRING ADDRESSES

| Address | Content | Context |
|---------|---------|---------|
| Segment `0x3EDE` in data seg | Miss message | Combat miss text |
| Segment `0x3EE7` | Hit message | Combat hit text |
| `3EDB:32F0` | "They're trying to actually kill you!" | Citadel attack narrative |

---

## 25. LAYERED STATE SYSTEM

> Story-state architecture is canonical in [`../story/story-system.md`](../story/story-system.md) §17.1.

## 26. FOUR-LAYER BLD INTERPRETER ARCHITECTURE

| Layer | Function | Segment:Offset | Purpose |
|-------|----------|---------------|---------|
| 1 | `fn0FDC_0008` | `0FDC:0008` | Entry point, loads BLD by index |
| 2 | `fn0FDC_01C0` | `0FDC:01C0` | Bytecode interpreter (0xE4-0xFF) |
| 3 | `fn1CD3_0004` | `1CD3:0004` | Room/bld interaction dispatcher (47 cases) |
| 4 | `fn1E56_03F5` | `1E56:03F5` | Text renderer (word-wrapping, margins) |

---

## 27. MAP FILES

> The map-file catalogue is canonical in [`file-formats.md`](file-formats.md).

## 28. BLD FILE INDEX / MAP EVENT MAPPING

> Map→BLD mapping is canonical in [`../story/story-system.md`](../story/story-system.md) §17.6.

## 29. C STRUCT EQ REFERENCE (UNBTECH.h)

| Eq Name | UNBTECH.h Line | Description |
|---------|----------------|-------------|
| `Eq_57354` | — | Main game state struct (story state; `w4FBA` lives in UI segment `0x3858`, not here) |
| `Eq_107947` | — | Per-story-slot struct (stride 0x7D = 125 bytes, aC744[]) |
| `Eq_80552` | — | Game-state segment `0x2A0F` struct (shop, credits, UI state) |
| `Eq_49571` | UNBTECH.h:54256 | Story slot segment reference |
| `Eq_107547` | UNBTECH.h:685747 | Story slot segment reference |
| `Eq_107577` | UNBTECH.h:685781 | Unit slot struct reference (stride 0x11) |
| `Eq_106563` | UNBTECH.h:684673 | Unit slot struct reference |

---

## 30. BLD CONTENT TYPE CODES

> BLD content-type codes are canonical in [`bld-bytecode.md`](bld-bytecode.md).

## 31. PRICE DISPLAY ENCODING (BLD text)

> BLD price encoding is canonical in [`../story/story-system.md`](../story/story-system.md) §17.11.

## 32. GAME ENTRY / MAIN FLOW

| Address | Purpose |
|---------|---------|
| `19EF:2D82` (linear `0x1CC72`) | Entry point of UNBTECH.EXE |
| `w0152` at offset `0x0152` | Main loop exit guard |
| `w014A` at offset `0x014A` | Main-loop world-render gate (nonzero=world render) |
| `fn0800_0000` at `0800:0000` | Main game loop (runs while `w0152==0`) |
| `fn0800_50C8` | Outer loop initialization |

---

## 33. PER-SHOT FIRE ROUTINE (`fcn.00012e8c`)

> Full per-shot transcript tables live in [`../combat-system.md`](../combat-system.md) §22
> (dr2/dr5/dr6/dr7/dr8 dossiers); this section keeps the verified addresses, stack frame,
> and trap recipe. All machine facts below were established live 2026-12-15/16 via paired
> `CPU_EXECUTION_ADDRESS` + register/stack/armor snapshots (dr5: 51 trips, dr6: 79, dr7: 72,
> dr8: 299 incl. a shipped-19DD-entry trap with caller retaddr attribution).

### 33.1 Routine shape and callers

Single function, single caller: `fcn.00014D34` calls `fcn.00012e8c` via one `lcall`
(link `0x12E8C`, 4795 bytes; runtime CS `0x1465`). No indirect branches into the
per-shot path exist (exhaustive `axt` over the region). Per-shot phase order:

1. TN buildup (`[BP-0x30]` sub/add).
2. **Path A/B dispatch on `[BP-0x28]` (target combat slot):** targets `0–3` (our mechs)
   and `0xC–0xF` (enemy mechs) jump straight to the hitloc phase (Path B); targets
   `4–0xB` and `≥0x10` (incl. observed infantry slots `17/19`) take the early-roll
   block (Path A). **Routing is by TARGET class, verified:** anti-infantry fire of any
   weapon (mech ML/LL included — prologue-verified `Jason's Mech uses a Med Laser on
   an enemy human. Hit! Killed him!`) goes through Path A and is silent on mech arrays;
   anti-mech fire goes through Path B with full Q/A instrumentation.
3. **E-site** (Path A early roll + TN compare; Missed!/Hit! strings `0x3ECD`/`0x3ED6`
   exist but no result line was ever observed on screen for E-runs — 12/12 silent).
4. **0971 hitloc site**: `lcall 0:0x19DD` (2D6) + row table at `0x2E40`
   (`[BP-0x54]` row from `ES:[...+0x2D11]`; `BX = 0x0B × row + roll`).
   Skipped entirely by Path A (which is why E-runs never trip Q).
5. Kick override (`[BP-0x48]==0x20` → `RNG&8` table `0x2E43`).
6. **`0x81` silent exit**: `test es:[si+0x2EE4],0x80` → `jmp 0x13B53`. Personal weapons
   (Shortbow `0x81`, Crossbow `0x88`, Pistol `0x65`, Rifle `0xF0` — live-verified flag
   bytes) fired at MECHS roll hitloc at 0971 then exit here: no cluster, no tohit,
   no result, no damage. (Verified cases: 14 in dr7, 4 in dr8, plus dr2 t01 retro-explained.)
7. **Cluster gate**: `cmp [weapon+0x2EE4],1; jbe` skips the cluster roll for flag ≤ 1
   (single-shot). Cluster site = C-trip: dr7 `c00` is the legitimate cluster roll for
   **SRM2 (`[BP-0x48]=0x1D`, `SI=0x1ED`, TN 3, hitloc `0x11`, pool 2)** — not an
   anomaly (the "flag-1 MGm" description was a doc error; dr8 had 0 C-trips).
8. **0A47 tohit site**: 19DD 2D6 → `cmp ax,[BP-0x30]` → `Missed!` (`DS:0x3EDE`) / `Hit!`
   (`DS:0x3EE7`) + hitloc display call. **Universal rule, zero exceptions in 130+ shots:
   hit ⟺ roll ≥ TN.**
9. Damage loop (`0x139C3`, back-edge `0x13B50→0x139C3` while `[BP-0x7C]≠0`):
   decrement at `ES:0x38DC`-based per-unit records (`BX` = slot stride `0x7D` +
   hitloc offset); kill cleanup `lcall 0xD43:0xA35`. **Pool init (static,
   `0x13888–0x138BF`):** `[BP-0x7C] = ES:[SI+0x2EE3]` (weapon damage byte,
   `SI = 0x11·widx`); if `ES:[SI+0x2EE4] > 1` (cluster) the C-site roll sets
   `pool = ES:[0x566c]:[7·roll + flag + 0x2E5E] × pool`. The kick branch
   (`[BP-0x48]==0x20`, `0x13810–0x1386E`) builds its pool from slot arrays
   (`−0x38CC`/`−0x3CB4`) ÷5 plus the `RNG&8` override table `0x2E43`. **Loop
   structure (static + live):** pass 1 `[BP-0x60]` is the armor-band hitloc
   (`0x11–0x1B`); content `[BP-0x52] = ES:[0x7D·[BP-0xC] + [BP-0x60] − 0x38DC]`.
   If `pool ≤ content` the **main path** subtracts pool from that armor byte
   and sets `pool=0` → crit guard skipped (armor-band `<0x1C`) → exit (this is
   why most A-stops never reach a crit site). Only if `pool > content` does
   the **Route-B transfer path** (`0x13A13→0x13AC4`) zero the armor byte, carry
   the remainder, then call `0x0E31:0x1122` (`0x13B15`, +`0x0B` armor→structure)
   and loop into pass 2. Pass ≥2 therefore runs on the structure band
   `[BP-0x60] ∈ 0x1C–0x23` (story slot `+0x1C..+0x23`, `CurrentStructure[8]`),
   where the crit flagger is actually called: **site-1** (`1465:0BDE`,
   main path `pool ≤ structure content`, fires iff `0x1C≤[BP-0x60]≤0x23`) and
   **site-2** (`1465:0C8D`, Route-B-only, same guard) — site-2 is UNREACHABLE
   from the main path (the `0x13A66` `{0x1F,0x20}` gate's `0x13A75` arm exits
   on every branch), so dr8 "doubles" are two consecutive passes, never one.
   Same-shot live pairs (A-stop → next crit-site stop, identical
   weapon/target/TN, 2026-12-16 mech battle) show the exact transform:
   A-time armor-band `[BP-0x60]` → guard band `+0x0B` (`0x11→0x1C`,
   `0x12→0x1D`, `0x13→0x1E`, `0x16→0x21`, `0x17→0x22`, `0x18→0x23`), and
   repeated passes step within band (`0x21→0x22`, `0x1C→0x1D`); guard reads
   never see the A-time armor-band codes. **Full `0x0E31:0x1122` map (jump
   table `cs:0x118E` = file `0x1289E`, decoded 2026-12-16):** armor `0x11–0x18`
   → `+0x0B` (structure); rear armor `0x19`→`0x1D`, `0x1A`→`0x20`, `0x1B`→`0x22`;
   structure transfers `0x1C` LA→`0x12` LT, `0x1D` LT→`0x15` CT, `0x1E` LL→`0x12` LT,
   `0x1F` Head→kill flag (`ES:[0xE484]=1`, no transfer), `0x20` CT→kill flag,
   `0x21` RA→`0x17` RT, `0x22` RT→`0x15` CT, `0x23` RL→`0x17` RT — i.e. the loop
   is the damage-transfer chain (armor→structure→adjacent armor→…);
   `ES:[0xE484]≠0` triggers kill cleanup `lcall 0xD43:0xA35` at `0x13B27`.
   Live check: C8D `0x21`→`0x22` runs via armor pass `0x17` (no crit guard
   trip). Post-shot exit via `0x13B53` (`call fcn.00014147`,
   `0x3986`/`0x2E3A` checks). Side notes (static): exact-depletion
   (`[BP-0x7C]==[BP-0x52]`, `0x13A16`) and Route-B `0x1C/0x21` hits set
   `ES:0x3986=1`; loop-head exits entirely on actor byte `0xFF`
   (`0x139CF`) and special-cases weapon `[BP-0x48]==0xB`.
10. **Depleted-absorption rule (transcript-verified ×3: `Hit Left Arm` / `Hit Left Torso` /
    `Hit Center Torso` all with zero array change):** damage lands iff the location has
    anything left; all-zero armor+struct absorbs silently; depleted armor + live struct
    takes struct-only damage; no overkill is ever recorded.

### 33.2 Instrumented addresses (ground truth for live traps)

| Site | Link linear | Live linear (runtime) | Runtime seg:off | Retaddr seen on R-trap | Role |
|------|-------------|----------------------|-----------------|------------------------|------|
| E | `0x13659` | `0x14E29` | `1465:07D9` | `1465:07DE` | Path-A early roll+compare (12 E-trips, all silent) |
| Q (0971) | `0x137F1` | `0x14FC1` | `1465:0971` | `1465:0976` | Hitloc 2D6 + `0x2E40` table → `[BP-0x60]` |
| C (cluster gate) | `0x1389A` | `0x1506A` | `1465:0A1A` | — | `flag>1` gate + cluster 2D6/table `0x2E5E`. Live-confirmed by dr7 `c00`: SRM2 (`[BP-0x48]=0x1D`, `SI=0x1ED`, TN 3, hitloc `0x11`, pool 2) — legitimate cluster roll; dr8 had 0 C-trips |
| A (0A47) | `0x138C2` lcall / `0x138C7` cmp | `0x15092` / **`0x15097`** | `1465:0A42/0A47` | `1465:0A47` | Tohit 2D6 → `cmp ax,[BP-0x30]` → branches |
| 19DD entry | file `0x4DDD` (bytes verified on disk 2026-12-16: `33 C0 9A …`; live match per in-session byte-match) | **`0x31AD`** | `017D:19DD` | caller-dependent (`1465:0976/0A47/07DE`, `0x0FAE:11e2`, `0x0728:*`) | Attested funnel for every observed in-battle 2D6 roll (`die+die` via `19F3` per static disasm). NOTE on R-snap `AX`: at 19DD *entry* `AX` is caller context, not dice (callee starts `xor ax,ax`); e.g. `0x0FAE:11e2` trips show `AX` = `0x7D`×arg1 (`125`/`625`), never 2–12 |
| F (crit flagger) | link `0x13A5E` (main path) + `0x13B0D` (**Route-B transfer path only** — entry `0x13A13→0x13AC4` on `[BP-0x7C]>[BP-0x52]`; verified byte-identical on disk + live 2026-12-16; exhaustive `9A AB 11` search = exactly these 2 callers) | `0x1522E` / `0x152DD` | `1465:0BDE` / `1465:0C8D` (dosbox: `0x1B0C:0BDE` / `0x1B0C:0C8D`; bias dosbox-linear = file + `0x4E40`, anchored by 19F3 skeleton + bD310-writer) | `0x0FAE:11e2`-class retaddr (19DD *inside* callee `0x0FAE:11AB`, fn start file `0x128BB` = link `0x0E31:0x11AB`, `55 8B EC` prologue) | `0x0FAE:11AB` = crit equipment-damage flagger (est. 2026-11-07 via `.Critical!`): 2D6 → scaled count `[BP-0xA]` → gated text (`1656:0281(4)` + `DS:0x315E`) → `0x80`-bit marking loop → actuator-nibble ANDs (`0x1C/0x1E/0x21/0x23`) → jump table on `arg2−0x1C`. Call args `([BP-0x60],[BP-0xC])`, fired iff `0x1C ≤ [BP-0x60] ≤ 0x23`. **Loop entry is conditional:** the Hit!-announce path (`0x139A3`, incl. the hitloc-display call `0x0E31:0x1B8F`) jumps to the exit-check, so the loop is entered only with pool `[BP-0x7C]≠0` (initial pool set post-0A47, `0x16CE1`; zero-damage/depleted hits exit with no trips). **Recompute fn `0x0E31:0x1122` mapped statically** (file `0x12832`, single caller — the loop-end rewrite): arg `∈[0x11,0x18]` (armor band) → arg+`0x0B` (crit band); arg `∈[0x19,0x23]` → jump table (`0x12/0x17/0x15`/flag/`0x1D/0x20/0x22` + 4). **Live: AX at site = `0x7D×[BP-0xC]`** (loop-head `mov ax,0x7D` + `imul`; e.g. `[BP-0x0C]=5` → `AX=625`, `[BP-0x0C]=4` → `AX=0x1F4=500`); **`[BP-0x0C]` = normalized target index** (`B28` if <`0xC`, `B28−8` if ≥`0xC`; live `B28=0xC→4`, `B28=0→0`; closed 2026-12-16); **SI = `[BP-0x48]×0x11`** (e.g. `0x1E×0x11=510` SRM4, `0x1F×0x11=527`). `.Critical!` ⟺ invocation, 6/6 observable (5 dr8 doubles + this battle's Rex SRM4); `0x80` marking is separately gated (4/17 with gains) |
| 19F3 entry (die) | file `0x4DF3` (verified: clean `55 8B EC` prologue on disk; live address by `file−0x1C30` arithmetic only — confirm by byte-match before trapping) | `0x31C3` | `017D:19F3` | — | `&7 reject>5, +1` single die per static disasm (not routinely trapped) |

> Address math (pinned 2026-12-15/16): `live = file − 0x1C30 = link_phys + 0x17D0`;
> runtime CS `0x1465` = link seg `0x12E8` + `0x17D`. Verify any address by byte
> signature before trusting arithmetic.

### 33.3 R-trail pairing method (required verification, not optional)

Arrival order alone (`q → a`) can be fooled by a missed trip. The R-trail makes every
shot fully attributable: trap `0x31AD`, read `SS:SP` (4 bytes) for the caller return
address, and require the chain `Q → R(0976) → R(0A47) → A` with weapon constancy
(`[BP-0x48]` equal at Q and A). Deviations and their proven meanings:
orphan = Q + single `R(0976)` (0x81 silent exit); E-run = E + `R(07DE)` only;
**q-less = `R(0976)` + `R(0a47)` + A with NO Q** — proven (5 encounters: dr6 ×2, dr7 ×2, dr8 ×1; dr5 clean) to be a
`CPU_EXECUTION_ADDRESS` trap flake (~1–2% of 0971 executions), NOT a game path
(static impossibility re-verified: single caller, no bypass, constant CS).
Filter map-idle noise by retaddr seg (`0x0728` loop fires ~70 R-trips/battle window —
fast-path resume without snap); `0x0FAE:11e2` R-trips are the crit-flagger's RNG
roll (22 in dr8: post-A / pre-next-Q, hits only, 17/36 hits, 5 double-site; see gap 12).
Harness: [`/mnt/data/opencode/dr8_drain.py`](/mnt/data/opencode/dr8_drain.py) v2
(`NOISE_SEGS` fast path + retaddr capture).

### 33.4 Prologue template rule (transcript-verified, dr6/dr8 Verbose captures)

Mech-class weapons render `<Name>'s Mech uses a <W> on …` (even vs infantry targets);
personal weapons render `<Name> uses a <W> on …` / `An enemy human uses a <W> on …`
(regardless of mount state — Rex fires paired ML as `Rex's Mech` early, then Rifle
E-runs bare-named after his likely dismount; his mech is never destroyed). Never use the
prologue template to infer mount state or allegiance; use SI/B28 + damage instead.
Known hitloc-name mappings (transcript): `0x11`=Left Arm (armor idx 0), `0x12`=Left
Torso (idx 1), `0x15`=Center Torso (idx 4). Invariant: hitloc code = damaged armor
idx + `0x11` (holds on every shot with mech damage, incl. struct-only splits).


### M5.3a — 0800:2C50 SPACE action menu + 0800:32B3 Load / 0800:35D3 Save menus (2026-12-25, `b467e49`, 65 OK)

- **`0800:2C50` SPACE action menu:** verified window 1 descriptor top/height mutation (not
  x/w): fresh `(14,13,25×7)`, party `(14,12,25×8)`; menu 1 rows 7/8 with
  `yoff=0,width=25,colour=0x0E`, draws frame id 1; strings DS:051F/0543/055B/0592; cursor fresh
  `(17,6)` / party `(17,7)`. Party gate is any story slot 0..3 byte0 != 0xFF; Allocate inserts
  at row 2 (Load 4/5, Save 5/6, Show 6/7). Menu suspends encounter/timer loop and blocks
  `phase_render` from overwriting; close repaints world+panel or clears when no map. New loop
  APIs: `loop_menu_reset/active/kind/audit/window/state/open_action`, `LoopMenuKind`,
  `LoopMenuMessage`, `LoopMenuAudit`. Non-Load/Save action rows are close-clean stubs flagged
  `action_unsupported` (`4D57` allocate, `378D` inspect, `3D40` overhead; `3BD0`/heal landed
  M5.3b `a8111a3`; `4D57`/`378D` landed M5.3c `4a01e8d`; `3D40` landed M5.3d `d92a227` — no
  action rows remain unsupported).
- **`0800:32B3` Load menu:** window 3 `(1,13,11×11)` at pixel `(8,104)` 88×88, **no frame**,
  `DS:05C7`, menu `0x28` file `0x2BCC0` (`yoff=1,width=11,rows=7,colour=0x0E`), cursor
  `(6,7)`, highlight bar x8..95 y=`(13+1+sel)*8`, Cancel row 6; slot rows set `DS:0158='1'..'6'`
  (`DS:0154 "Game0"` → `Game1..6`). Missing `GameN`: clear window3 + `DS:640` + `GameN` +
  `DS:658` (`06 0F`) + key wait. Invalid version: clear + `DS:601` + key wait; original then
  runs `34D3` fixups — C keeps pre-load state unchanged (documented U-SAVE-4 boundary).
  Missing `INFOCOM.CMP`: original enters `2913` disk-swap retry loop; C HARNESS keeps menu open.
- **`0800:35D3` Save menu:** gate `D34E == state[0x42]` before menu. Refusal: window 7
  `(14,10,25×5)` clear + frame 0 + `DS:6D2` + `1F3D:086A` 50-retrace/drain + key wait. Normal:
  window3 clear + `DS:0673`, menu `0x28`, no frame, cursor `(6,7)`, Cancel row 6 without key
  wait. No overwrite confirmation. Original opens `INFOCOM.CMP`, then opens existing `GameN`
  write-only without truncation (new via `AH=3Ch`), writes version `0x0C` + `0xF44` body +
  cursor X/Y with per-write length checks. Success: no message/key wait, tail repaint.
  Failure: clear window3, window fg `4` (`2` on adapter 0), print `DS:6AD` (`06 0F`) + key wait
  + tail. C `saveload_capture`/`saveload_save_slot`/`saveload_save_slot_path` implement the
  capture/write; `saveload_load_slot_status` returns `OK/NO_FILE/NO_INFOCOM/BAD_SAVE`; test
  overrides `saveload_set_load_override`/`saveload_set_save_override`; `world_write_file`
  writes under `--workdir`/CWD.
- **Persistent selection quirk:** shared menu records (`menu 1` / `menu 0x28`) retain the last
  confirmed selection across reopen (e.g. after Load Five, next Save opens on row 4) — faithful
  `0B5E` record +8 persistence; `loop_menu_reset` resets it in tests.
- **Verification:** new group 65 `selftest_save_load_menus`, 65 OK data/no-data; 64 prior
  groups/26 BLD pins/fresh pins/HUD pins unchanged. Real SDL temp workdir: fresh SPACE 7 rows;
  Load Five GAME5 → 57 credits/Jason/Rex/Russ/cursor; Save temp GAME3 3913 B differs from GAME5
  by one byte (offset 3344 = `D323` econ_cycle `0x58→0x44`) proving unknown-byte preservation;
  tracked `GAME1..6` untouched. HARNESS/OPEN: non-Load/Save rows stub (3BD0/heal closed M5.3b); refusal delay/key drain
  collapsed; invalid-load pre-load state U-SAVE-4; `1631:032F(0)`/`28CC(1)` tail disk/flush
  side effects; existing-file truncation differs on longer files (`fopen wb` vs write-only
  no-truncate); no overwrite confirm; MAP1 assumption/other-map saves and `D346!=0`
  `135D:0004` endgame room reveal graphics/0AB6 body OPEN (ordinary BLD entries use the
  `DS:0x141A` scene clip, not 135D; corrected 2026-12-27e).

### M5.3b — Settings `0800:3BD0` + field heal `0800:2D72`/`1431:000A(0)` (2026-12-25, `a8111a3`, 66 OK)

- **Settings `0800:3BD0`:** uses current window 1 from `2C50` (no `0281`/`0004`); clear+`03F5`.
  Main `DS:0x896` + dynamic `DS:0x8C9 "ff"`/`DS:0x8CC "n"` + `DS:0x8CE`, menu `0x21`
  (`yoff0,width25,rows6,colour0x0E`, cursor end `(6,5)`). Movement `DS:0x8F9`, menu `0x27`
  (`yoff1,rows3`, selection `[015A]-1`, extra `--` when 4, restored yoff0, cursor `(10,3)`,
  results 0/1/2 → `[015A] 1/2/4`, `D34E`/`state[0x42]` forces 1). Speed `DS:0x92F`, menu `0x22`
  (`yoff0,width25,rows6,colour0x0E`, cursor `(8,5)`, `[015E]=0..5`, boot default 2, calls
  `0800:4CAC(1)`). Outtake `DS:0x95D`, menu `0x26` (`yoff1,width25,rows3,colour0x0E`, cursor
  `(12,3)`, stores `[015A]/[015E]/D35B`, calls `4CAC(1)`). Quit `DS:0x993` then `DS:0x9CF` same
  cursor, wrapped rows 13–17 incl. `Yes No`, `1A13(0)` default No; Y/y/Left=Yes,
  N/n/Right=No, Enter/Space confirm; writes `[0152]=1/0`. `D35B` = `BldState.state[0x4F]`,
  inside the state block (`SAVEGAME_DS_OUTTAKE=0xD35B`, body `0xD47`, file `0xD48`);
  `0800:33FE` copies it to menu `0x26` record+8 `[53E6]:02F8`; `DS:0xAC4` masks `0x0003`,
  `0x000F`, `0x003F`; `0800:48B7` takes outtake path when `(raw_draw & mask)==0`.
- **Heal `0800:2D72`:** pushes 0, calls `1431:000A(0)`, then `2D9F` calls `1F3D:06C3` border
  repaint; same free helper as BLD case 0x18, no `1631:1FDF`. New public
  `bld_hospital_free(BldState*)`; `BLD_STATE_35B=0x4F`; `4CAC(1)` via
  `loop_world_panel_draw(...,1)`, `4CAC(0)` via heal event sink; C623 clamp/D335=0x3F exact.
- **APIs/audit:** `LOOP_MENU_SETTINGS`, `_SETTINGS_MOVE`, `_SETTINGS_SPEED`, `_SETTINGS_OUTTAKE`,
  `LOOP_MENU_QUIT`, `LOOP_MENU_HEAL`; `LoopSettingsKind`, `LoopHealResult`,
  `loop_menu_yesno_state`, `loop_settings_kind/speed_value/outtake_value/sound_value/outtake_mask`.
- **Tests/real play:** new group 66 `selftest_action_settings_heal`, 66 OK data/no-data; all
  prior 65 groups/26 BLD/HUD/fresh pins/BLD case 0x18 pins unchanged. Real SDL temp workdir
  verified all settings submenus/values/dynamic sound/quit Yes; heal fresh/GAME5 Nobody is
  wounded (window7 with action-menu frame); wounded temp GAME5 shows Russ Hospital Surgery/Field
  Surgery Kit/Jason healing/Press a key. **HARNESS/OPEN:** combat speed `[015E]` stored/audited
  but actual `0xC*[015E]` delays not wired; outtake mask/helper exposed but full EA/48B7
  presentation not wired; heal 50-retrace counted/keywait any-key, D335/4CAC(0) before dismiss
  (original keywait precedes; final state exact, timing collapsed); 4CAC window select-back not
  reflected in menu accessor for heal; Allocate `4D57`/Inspect `378D` landed M5.3c `4a01e8d`;
  Overhead `3D40` landed M5.3d `d92a227`.

### M5.3c — Allocate `0800:4D57` + Inspect Character `0800:378D`/`0DAB:1AFE` (2026-12-25, `4a01e8d`, 67 OK)

- **Allocate `4D57` gate:** 9 bytes `ES:[0x7A4..0x7AC] & 0x80` with `ES=[53C8]` = 1DE9 render
  segment (`live-capture4/ev028_03AB_map.bin+0x7A4` = `9d 9e 9f 3e 3c 26 3f 39 27` is
  cursor `0x0220/0xC041` block 2,4 per M4.4b1; GAME5 save cursor `0x0215/0xC035` exact codes
  `98 99 9a 9c 9d 9e 3e 3e 3c` → refusal). Pass: `1467:0002(0)` → `4CAC(1)` → `0388`. Fail:
  `1CD3:17C6` window7 + `DS:0xACE` (`It would be dangerous to dismount so close to a populated
  area.`) + `086A` delay + `0259` key wait. Added `loop_world_block_codes[_set]`,
  `bld_assign_1467_0002`, `bld_party_menu_candidates`, `BldState.heat[8]` (runtime-only
  `[5458]:slot+0x6E`, not saved).
- **Inspect `378D`:** window6 (14,1,25×23) clear/frame0; prompt `DS:0x6FF` rows1–3 Yes/No row4;
  labels `DS:0x772/0x7A3` green 0A; pilot/health line row4 overrides `Health:`; armor paragraph
  row8 `4DDB[type]−C622`; traitor tell `D333 && D331==slot` `DS:0x7FF` row8 fg0E sets
  `[53EC]:374A=1` and skips armor; MedKit/Mapper/Field Surgery Kit toggles `D450`/`D33D`/
  `D451`; mech roster `1CD3:0D` rows `D31A+1`. Added detail menu kinds/accessors
  (`LOOP_MENU_INSPECT_PROMPT/MECH/CHAR/CHAR_DETAIL/MECH_DETAIL`, `loop_menu_inspect_detail/
  character`, `LOOP_MENU_MSG_ALLOCATE_DANGER`).
- **Detail `0DAB:1AFE`:** header `DS:0x127E`, name/tons 0E, pilot 02, rider 03/Unknown/None,
  skill bars, armament bar `C74A+count(==0x22)`, armament rows weapon index v−1 + loc bands +
  bit7 dim 08, actuators low legs/high arms vs +0x69/+0x6A, 11 armor/aux bars DS:131C/1332/1306,
  heat clamp 0..30; pre-detail heat zeroing for selected story slot; `BTSTATS.CMP` load-once
  background via `render_icn_load` + `scene_unpack`.
- **Tests/real play:** group 67 `selftest_action_allocate_inspect`, 67 OK data/no-data; all 66
  prior/26 BLD/fresh/HUD pins/BLD case0x18/M5.3a/b checks green. Real SDL temp workdir: fresh
  Inspect Character window6/character screen (Jason/Weapon Cudgel/Armor None/health/skills/
  flags), startup GAME5 party prompt/roster/detail with BTSTATS background, Allocate with
  live gate pass/refusal staged via gdb (refusal text rows 10–12), tracked saves untouched.
  **HARNESS/OPEN:** `1467:0002` interactive assignment loop remains delegated
  `BLD_UI_1467_0002`; `1AFE` multi-pass palette cycling/heat-bar blink timing OPEN; delays
  counted; out-of-range indices/`arg>=12` guarded; C real-play load does not refresh 1DE9
  `0x7A4` table before SPACE (gate staging via setter/gdb; selftest exact gate).

### M5.3d — Show Overhead Map `0800:3D40`/`3FAE` + visibility block (2026-12-25, `d92a227`, 68 OK)

- `bld.h/.c` adds `BldState.visibility[2048]` (`BLD_VISIBILITY_BYTES`) mapped from/to the save
  body visibility block (saveload round-trips preserve fog bytes) and `bld_invoke_0800_2da8()`
  for exit 3×3 refresh. `loop.h/.c`: `LOOP_MENU_OVERHEAD`, `LoopMenuAudit.overhead_*`,
  `loop_visibility_reveal()`, full `3D40` input/cursor save/restore/arrows/SPACE/forced exit,
  and deterministic `3FAE` renderer.
- **Decode corrections (verified ASM/capture):** centre cell builds/loads `MAP<cellByte>.MTP`
  (`3B68/3BB6/3B22`, `28CC(1)`, conditional `28CC(2)`), not a label; `<0x90` tile branch is
  TINYLAND via `state:4588 + tile*0x20`, `>=0x90` is MAP chunk via `1F51/45C2`; `1F04` row
  stride is `0x28`; `0971` clears DX before direction-bit assembly; forced non-SPACE exit
  when `D346!=0 || D310==0`; GAME5 cursor `0x0215/0xC035`.
- **M5.3d gates/tests:** group 68 `selftest_action_overhead_map` 68 OK data/no-data; all 67
  prior groups/26 BLD pins/fresh/HUD/action-menu pins unchanged. Real SDL temp workdir:
  fresh Show Overhead Map hidden-map/cursor/hint `Press any key to return to game.`,
  Right/forced exit returns pixel-identical world; GAME5 map/cursor/hint
  `Arrows to move, space to exit.`, arrows change overhead view, SPACE exit 0-pixel-diff
  world/panel. **HARNESS/OPEN:** timed blink redraws collapsed (one raw `207F:0BC0` draw per
  `3FAE` render iff cursor on-screen); `135D:0327` table swap/`D178&=0x7F` counted no-ops;
  DOS drive-select `28CC/207F:014C` and missing-`MAPn.MTP` retry loop HARNESS; TINYLAND cells
  beyond loaded range/palette-cycle timing/live capture frames OPEN.

### M4.4b1 full 0800:2DA8 refresh / block-grid / 1DE9 codes (2026-12-26, `743530c`, 69 OK)

- `Bld2da8Host`/`bld_invoke_0800_2da8_host`/`bld_invoke_0800_4621`, `BldState.alt_x_table[16]`/
  `alt_y_table[16]`, map2da8/drive_select/ICN counters/audit, parallel exact 1DE9 model
  (`loop_world_exact_*`, `loop_world_invoke_2da8`, `loop_world_refresh_after_load`); 32B3/startup
  load full 2DA8 refresh (mirror to preserve M5.3a save/RNG pins), 3D40 exit exact refresh,
  4D57 gate codes exact, 4DC7/new-game exact model no extra draws. Static cell table `2965:0030`/
  EXE 0x2B2B0 sparse 256B (0x28,4B,62,66,7D,8A,A6,B9,C2,CC,D5). MTP read always runs; only
  trailing `28CC(2)` conditional on n==1||n==0xB||signed n>=0xE; 28CC is DOS drive-select
  INT21h AH=0Eh. MTP offsets: 5 header, 0x80 NPC names, 0x100 building names, 4×0x20 X/Y/altX/
  altY, 0x10 slot map, 0x08 tail8, 0x1000 raw tiles +0x21D; ramp 0x90++ DS:170[cell] at
  `(header[2]<<3)+header[1]` rows=height>>3 cols=width>>3 stride 8. GAME5 MAP5 32×32 cursor
  0x0215/0xC035 -> codes `98 99 9a 9c 9d 9e 3e 3e 3c`; ev028 codes `9d 9e 9f 3e 3c 26 3f 39 27` =
  cursor 0x0220/0xC041 (block 2,4); fresh MAP1 exact 4DC7 codes `93 94 95 9b 9c 9d a3 a4 a5`.
  HARNESS/OPEN: mirror refresh preserves save RNG/D390/state vs original advances/rewrites;
  207F:00D1 EGA counted; 0800:2913 missing-file retry headless; non-EGA paths OPEN.
  GAME5 saved-cursor MAP5 promotion landed 2026-12-27 (71 OK; §Fresh page transition). Group 69 69 OK.


### Fresh new-game start correction (2026-12-27, 70 OK)

- **State/indices:** `0800:4DC7` sets `D55E[4]` (`D562`) = 0x96, `409A[4..11]` = 0x10 (slots
  0..3 = 0, D55E[0x10..0x17] = 0xFE, random 8 draws fill D55E[0..3]/[0xC..0xF]). `0800:051B`
  party layer (`0800:068F`) reads `409A[4+i] + D55E[4+i]` → fresh descriptor `0xA6` (8×8
  on-foot) at (208,96); story/fade layers read `409A[i]+D55E[i]`. Fresh block codes exact
  4DC7 order `104E(CC) -> 2DA8(4,1) ramp -> 1886 -> 1314` = `93 94 95 9B 9C 9D A3 A4 A5`.
- **Render/pins:** map-only `DE4150AE`, overlay `89554320`, full `96CB3402`, panel `7DF2D70B`;
  overlay diff 32 px inside 8×8 at (208,96). Live 11:55 4-plane capture raw chunky `FA1BAA06`
  / map `3622A872` / panel `A50BCF3D` matches our `--new-game --frames 4` 64000/64000; resident
  2FE8:0 fold maps it to `map_mcp.png` 64000/64000 (mapped full `3C775705`, map `20C3C435`).
  `--render-world` PPM md5 `c0067d448630bb05953802f108af1551`.
- **Presenter:** SDL now keeps the 2FE8:0 attribute map active in-game (`--new-game`/`--world`
  install it, startup no longer resets to identity); PPM dumps remain raw source indices.
- **Map passability/route:** straight 23L+89D from fresh blocks at prop `0x79` (tile 23,20);
  corrected route reaches 0C2D/C072 + Right triggers Training Center slot 0. M3.2a v60 forced
  fresh encounter spawns mask `00A40000`/91 draws/6 rejects but 28DB scan does not engage
  (rounds/shots 0). M3.3a/3b real-map battle view pin `CC4C1847`.
- **Selftest:** new group 70 `selftest_fresh_start`; 71 OK data+no-data (no data skip after
  2026-12-27c direction-label wiring; `walk1` `AF82112F` matched).
  `world_map_apply_raw` + 0800:218F queue drain landed 2026-12-27 (§Fresh page transition);
  direct harness paint-only jumps remain render-only; building prompt/entry scene clip landed
  2026-12-27e (window7 prompt, O17 Citadel frame exact; see engine/viewport.md);
  animation phase differs by capture instant.

### Emulated-original world visual parity (2026-12-27d, 72 OK)

- Live Spice86 EGA-index 4-plane frames vs C full 320x200 frames: fresh/Right/Right+PgDn
  across all 3 `240B` phases are byte-identical 64000/64000 (9/9 frames; raw frames, no
  palette fold). Required fixture `fixtures/runtime/world_visual_parity_v1.json`
  (`world_visual_parity_v1`); group 72 `selftest_world_visual_parity`; local
  originals/C/side-by-side PNGs `/mnt/data/opencode/world-visual-verify/`. See
  [`../engine/viewport.md`](../engine/viewport.md) Emulated-original world visual parity.

### Fresh page-transition runtime tables (2026-12-27, 71 OK)

- `0800:218F` queue drain: `map_window_scroll_step` (new per-axis API) writes 9F3 (cell index)
  / 9F6 (static-table index) on page change; `world_process_refresh_queue` maps through
  `OV_CELL_TABLE` → map number, calls full `2DA8` (MAPn.MTP read, table copies, cell ramp, 8
  shared-RNG stock draws) + `1DA8`, clears queue slots. `world_traverse_exact` runs vertical
  scroll → drain → horizontal scroll → drain → 1314/1DF8, matching 0800:218F exactly. Temp
  BldLink RNG callback draws the shared `rng_draw()` roller.
- `world_map_apply_raw` updates runtime `WorldMap` header/names/X/Y/alt/slotmap/tail8/raw+tiles
  from the map file, reallocating tile buffers as needed; `loop_2da8_grid_ramp` updates both
  exact and paint 1DE9 pages plus WorldMap. Exact page codes sync from paint after every moved
  step's 1314.
- Evidence: C4→C3 movement (cursor 0400/C000 → 037F/C000) loads MAP5 into cell 3
  (`map2da8_calls=1/rng_draws=8/file=MAP5.MTP`, WorldMap 32×32/slot0=5/Mechit-Lube/
  0x022C,0xC008, RNG +8 draws, codes match); diagonal down+right 0B7F/607F → 0C00/7000 drains
  vertical w=0x7B → 0x8A MAP2 cell6 then horizontal w=0x7C → 0x7D MAP3 cell5
  (`calls=2/rng_draws=16/last_map=3/last_cell=5`, final WorldMap MAP3 0x0D36/0x7038,
  RNG +16 draws, codes match); CC→CD empty window no 2DA8/RNG; GAME5 save refresh promotes
  MAP5. Group 71 `selftest_world_page_tables`; OPEN direct paint-only jumps / full save matrix.
