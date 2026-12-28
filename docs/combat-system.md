# Combat System — Reverse-Engineering Specification

> Canonical combat reference. Consolidated from the former `TECHNICAL_ANALYSIS.md`
> (combat sections + ammo lifecycle). See `docs/INDEX.md` for the documentation map.

## Combat System Analysis

The combat system is split across two code segments that are **not** covered by the Reko decompiler output:
- **Segment 19EF** (linear 0x1A861-0x1BCE8): Movement, RNG, fire phase, grid adjacency, damage application
- **Segment 1000** (linear 0x105C5-0x14672): Combat loop, targeting, LoS/range check, weapon data access
- **Segment 0000** (linear 0x30DD-0x3113): **2D6 to-hit roll generator** (`ghidra_guess_0000_30DD_030DD`)

Source: the **Spice86-generated decompilation** of both segments, now in-repo —
[`../reko/gencode/`](../reko/gencode/) (older Spice86; uses the game segments `19EF`/`1000` cited
below) and [`../reko/gencode-current/`](../reko/gencode-current/) (current Spice86; runtime segments).
See [`engine/segments-19ef-1000.md`](engine/segments-19ef-1000.md).

---

## B2 verification — combat formulas vs decompilation (2026-09-28)

Re-checked the core formulas against the recovered/regenerated decompilation. **Confirmed accurate:**

| Formula | Spec | Verified in code |
|---------|------|------------------|
| **To-hit base** | `targeting_return*2 + 4` | `[BP-0x5c] << 1 + 4` → `[BP-0x30]` (`1000:481A`) ✓ |
| **Kick override** | weapon 0x20 → TN = 3 | `cmp [BP-0x48],0x20` → `[BP-0x30] = 3` (`1000:4822`) ✓ |
| **Skill term** | `fn1554(unit, 0x24) + fn1554(unit, 0x25)` | `1000:483C`/`484E` ✓ |
| **Attacker movement** | order-queue byte0 +1: stationary `0xFF`→0, Walk `0x00`→+1, Run `0x01`→+2, Jump `0x02`→+3 | `IMUL 0x30`; `ES=[0x5654]; AL=ES:[BX+0x32C6]; CBW; INC; ADD` (`1000:4863` = `1AE8:02E0`) ✓ (corrected 2026-12-17; not terrain) |
| **Target movement** | `[0x5656]:0x2D1A[target moved steps 0..12]` = `00 00 00 01 01 02 02 03 03 03 04 04 04` | `1000:4883` (`1AE8:02E0`..`0321`) ✓ (classic target-movement ladder; not terrain) |
| **Story penalty** | `+2 if 0xC79B != 0` | `cmp ES:[SI+0xC79B],0` → `TN += 2` (`1000:48CC`) ✓ |
| **Heat generation** | `weapon[0x2EE5] & 0xF` → `unit+0x92` | `IMUL 0x11`; `AND 0xF`; `[BX+0x92] += AL` (`1000:48E3`) ✓ |
| **Heat penalty** | thresholds **8/13/17/24 → +1 each** | `cmp [BX+0x6E],{8,D,11,18}` → `INC [BP-0x30]` ×4 (`1000:48FD`) ✓ |
| **Ammo (enemy mech)** | `0xC363 + 0x7D·slot + phase`, `0xFF` sentinel | `IMUL 0x7D; + 0xC363`; `cmp …,0xFF; DEC` (`1000:47FA`) ✓ |
| **RNG (rotate-through-carry)** | §16 algorithm, state `384B:4FC0` | `DS=0x1DDC; ES=0x384B; SI=0x4FC0; AL=S0>>2; RCL S2; RCL S1; CMC; SBB AL,S0; SHR AL,1; RCR S0; AL=S0^S1` (`19EF:0BC0`) ✓ |
| **Hit location A** | `RNG & 0x8` → `[0x566A]:0x2E43` → `[BP-0x60]` | `AND BX,0x8; ES=[0x566A]; AL=ES:[BX+0x2E43]` (`1000:4F60`) ✓ |
| **Cluster weapons** | skip table if col ≤ 1; `2D6*7 + col` → `[0x566C]:0x2E5E` | `CMP ES:[SI+0x2EE4],1; JBE skip; CALL 30DD; IMUL 7; BX=col+2D6*7; ES=[0x566C]; AL=ES:[BX+0x2E5E]` (`1000:4F92`) ✓ |
| **Heat dissipation** | pool→penalty via `wLoc06` (order-mode+1: stationary 0/walk 1/run 2/jump 3 or move-count if jump>3; aux/actuator/0x22 terms, signed pool); surge `+6`/counter--; relief `-4` if `32AE!=0 && 3750<0x10` (legacy C names `heat_vis`/`heat_range`; 32AE = render-derived terrain/cover modifier, 3750 = raw tile property — not heat); clamps 0..`0x1E` (group-index quirk) | `0FAE:0C63` (old label `1000:07D2`–`0883`), §24.2 ✓ |
| **Damage slot-advance** | `[0x11..0x18] → +0xB`; else internal jump table | `CMP arg,0x11 / 0x18 → ADD AX,0xB` (`1000:0B3D`) ✓ |
| **AI targeting** | scan story props `0x33..0x55`: `0x7D·unit + prop`, `[0x558E]:0xC724`, mask `0x7F`, keep `0x10..0x20` | `[BP-4]=0x33; IMUL 0x7D; ES=[0x558E]; AL=ES:[BX+0xC724]; AND AX,0x7F; range 0x10..0x20` (`1000:0AC9`) ✓ |

**Still open (2026-12-17):** Ring 5c detail items (AI targeting C2, per-round sequencing micro-items:
`0x3800` producer/first-pass unit loop/tile loop/`BP-120` `round_count` semantics/epilogue,
crit presentation, unverified ammo/heat-sink/walk offsets; A6 room/dummy `E48E`/`0EC0:0C72`
micro-open) — see [`WIP.md`](WIP.md). A7 wrap-up, A6 kill cleanup and the 12-pass sequencing
engine are ported; differential gates: `btech-c` `combat_diff.py` 209/209.

---

### 1. OVERALL COMBAT FLOW

> **Scope.** This is the **combat-side** flow. The encounter **trigger** (world-map walking:
> `RNG & bD330 == 0` + `bD310`/`bD346` guards) is canonical in [`world-map.md`](world-map.md)
> §17.1–§17.2, §17.5; the left-panel narrowing is `w4FBC` (engine) →
> [`engine/viewport.md`](engine/viewport.md); enemy population/positioning is §20 below.

```
COMBAT ENCOUNTER (two triggers: walking on world map 0800:192 or BLD script action menu)
  │
  ├─► Walking encounter: main loop checks RNG & bD330 == 0 every frame (see §16)
  │   → fn183B_000A initializes combat, populates enemies (no w4FBC write; panel geometry unchanged)
  │
  ├─► BLD script encounter: action menu at 0D27, "fight" choice (no panel-width change)
  │
  ├─► w4FBA unchanged; w4FBC is read only in 1F3D:049D's CGA decode tail (inert on EGA); no 183B:000A write exists
  │
  ├─► COMBAT HANDLER (ghidra_guess_1000_458C_1458C @ 0x1458C)
  │     │
  │     ├─► INIT PHASE:
  │     │   ├─► Save cursor position from 0xA44B/0xA44D
  │     │   ├─► Zero-initialize 24-byte combatant array at [BP-0x78] (per-unit state)
  │     │   └─► Zero-initialize 24-byte array at ES:0x78[unit] (external state)
  │     │
  │     ├─► MAIN LOOP (iterates unit slots [BP-0x28] = 0..0x17, max 24):
  │     │     │
  │     │     ├─► Unit ID range classification:
  │     │     │   ├─► 0..3 (indices 0-3) → player lance (4 MechWarriors)
  │     │     │   ├─► 4..0xB (4-11) → player infantry (8 slots)
  │     │     │   └─► 0xC..0x17 → 12-15 enemy mechs; 16-23 enemy infantry
  │     │     │
  │     │     ├─► Check ES:[ID*2 + 0x406A] != 0 (unit alive/active?)
  │     │     │   └─► If 0 → skip unit (dead/inactive)
  │     │     │
  │     │     ├─► Call ghidra_guess_1000_0934_10934(unitID, param):
  │     │     │   └─► Returns AX (action code: 0-3)
  │     │     │       AX < 3 → unit can act
  │     │     │       AX >= 3 → skip unit
  │     │     │
     │     │     ├─► AI TARGET SELECTION (shared pipeline):
     │     │     │   └─► Call ghidra_guess_1000_0AB2_10AB2(stageCounter, unitID)
     │     │     │       → Scans story state properties offsets 0x33-0x55
     │     │     │       → Each property byte = (target_slot_id + 1) in range 0x10-0x20
     │     │     │       → Selects n-th valid target where n = stage counter
     │     │     │       → Validates story state byte at offset 0x27+stage ≠ 0
     │     │     │       → Returns target ID or 0xFF (no target)
     │     │     │
     │     │     ├─► MOVEMENT PHASE (if unit can act):
     │     │     │   ├─► Push unit coords (ES:[ID*2+0x4004], ES:[ID*2+0x4036])
     │     │     │   ├─► Push cursor coords (0xA44B, 0xA44D)
     │     │     │   ├─► Call unknown_19EF_0971_1A861 (movement dir calc)
     │     │     │   └─► Returns direction code in AX (-1 = no move)
     │     │     │
     │     │     ├─► TARGETING PHASE:
     │     │     │   ├─► Updates cursor position to target unit's coords
     │     │     │   ├─► Calls ghidra_guess_0000_2EBB_02EBB (coordinate utility)
     │     │     │   ├─► Pushes (attackerID, targetID + targetX, targetY)
     │     │     │   └─► Calls ghidra_guess_1000_160E_1160E (LoS validation)
     │     │     │       → Ray-casts from attacker to target using 8-direction vectors
     │     │     │       → Checks tile blocking property (b07AD) vs skill gate (t0150)
     │     │     │       → Returns AX=0 (blocked) or AX≠0 (LoS clear)
     │     │     │
     │     │     ├─► TO-HIT SETUP:
     │     │     │   ├─► Weapon slot lookup (infantry slots 4-11/16-23 share the shortcut):
     │     │     │   │   AX = 0x11 * weapon_slot → ES:[BX+0x2EE8] = skill class (+0x10)
     │     │     │   │   Compares with currently equipped weapon, inc counter if match
     │     │     │   │   Ammo check: if finite → check remaining, handle out-of-ammo
     │     │     │   │
     │     │     │   ├─► TN computation at [BP-0x30]:
     │     │     │   │   AX = targeting_return * 2 + 4 → base TN
     │     │     │   │   If weapon type 0x20 (kick): override TN = 3 (plus kick actuator popcounts)
     │     │     │   │   + attacker movement mode (order byte0 at 0x32C6 + 1: stationary 0, walk +1, run +2, jump +3)
     │     │     │   │   + target movement modifier (table 0x2D1A[target moved steps 0..12])
     │     │     │   │   + story state penalty (+2 if 0xC79B != 0)
     │     │     │   │   + heat penalty (thresholds 8/13/17/24 → +1 each)
     │     │     │   │   - pilot skill byte (1AE8:071B-0747: weapon +0x10 skill class → unit record [4+class] at C614)
     │     │     │   │   + target terrain/cover modifier (0x32AE signed >>3 mech / >>1 infantry; legacy field heat_vis)
     │     │     │   │
     │     │     │   ├─► Heat generation: weapon heat (0x2EE5 & 0xF) added to unit heat pool
     │     │     │   │   Player units → ES:[BX+0x92], Enemy units → ES:[BX+0x8A]
     │     │     │   │
     │     │     │   ├─► Hit check: 2D6 roll >= [BP-0x30] → HIT, else → MISS
     │     │     │   │
     │     │     │   └─► unknown_19EF_1886_1B776 (fire phase per body part)
     │     │     │
     │     │     └─► POST-FIRE: call unknown_19EF_1DF8_1BCE8 (cleanup)
  │     │
    │     └─► EXIT: loop termination → w4FBC = 0, story state update
    │         (ordinary victory/elude do not write D330; traitor cleanup
    │          183B:0CA1 sets D333=0, D330=0x7F only on its traitor gate)
   │
   └─► Return to world map
```

---

### 2. MOVEMENT PHASE

**Function:** `unknown_19EF_0971_1A861` + `split_1000_A8C6_1A8C6`
**File:** `GeneratedCode18.cs` (lines 1058-1379)
**Segment:Offset:** 19EF:0971 (linear 0x1A861)

**Parameters (stack):**
| Param | Stack Offset | Description |
|-------|-------------|-------------|
| Source X | `[BP+0x6]` | Stored to DS:0x238 |
| Source Y | `[BP+0x8]` | Stored to DS:0x23A |
| Dest X   | `[BP+0xA]` | Stored to DS:0x23C |
| Dest Y   | `[BP+0xC]` | Stored to DS:0x23E |

**Algorithm:**
1. **Delta calculation:**
   - `dY = SourceY - DestY` (signed, with sign extension via `DEC DH` if negative)
   - `dX = DestX - SourceX`
2. **Coarse quadrant:** Determines which of the 4 quadrants the target lies in, sets base direction bits in `DX`
3. **Binary search refinement** (`split_1000_A8C6_1A8C6`):
   - Compares `2*|dY|` vs `|dX|`, then `2*|dX|` vs `|dY|`
   - Builds up nibble bits `0x8 | 0x4 | 0x2 | 0x1` in `DX` representing 16-way (or 32-way) angle
4. **Final lookup:** `DX` indexes table at `DS:[BX + 0x240]`
5. **Return:** `AL` = direction byte (CBW sign-extends to AX)

**Return values:**
- `0xFFFF (-1)` = no valid move (source == dest or error)
- Otherwise 0..31 or 0..15 = direction index

---

### 3. AI TARGET SELECTION

**Function:** `ghidra_guess_1000_0AB2_10AB2`
**File:** `GeneratedCode10.cs` (lines 3913-4062)
**Segment:Offset:** 1000:0AB2 (linear 0x10AB2)

Called for acting units during the combat loop (shared targeting pipeline, §23.4). The caller at `GeneratedCode13.cs:1953` pushes:
| Param | Stack Offset | Source | Meaning |
|-------|-------------|--------|---------|
| `unit_id` | `[BP+0x6]` | `[BP-0x2]` (slot iterator) | Current unit slot ID |
| `stage_counter` | `[BP+0x8]` | `[BP-0x42]` (phase sub-counter) | Which target in sequence to select |

**Algorithm:**
1. Initialize: `[BP-0x2] = 0` (match counter), `[BP-0x8] = 0xFF` (result = no target), `[BP-0x4] = 0x33` (first property offset)
2. Iterate through story state property offsets **0x33..0x55** (35 properties) for the current unit:
   ```
   For each property_offset in 0x33..0x55:
     SI = 0x7D * unit_id                  // story state base for this unit
     BX = property_offset + SI             // property byte within story state
     ES = DS:[0x558E]                      // story state segment
     AL = ES:[BX + 0xC724]                 // read story state byte
     DI = AL                               // save full value
     AX = AL & 0x7F                        // mask off high bit (bit 7)
     
     if (AX < 0x10 || AX > 0x20)           // property must be in range 0x10-0x20
         goto NEXT
     
     // This property is a valid target reference
     match_count = [BP-0x2]
     [BP-0x2]++
     
     if (match_count != stage_counter)      // not the n-th match
         goto NEXT
     
     // SELECTED: this is the target for current stage
     [BP-0x8] = DI - 1                      // target_id = full_byte_value - 1
     
     // Validate target:
     BX = stage_counter + SI                // use stage counter instead of property offset
     if (ES:[BX + 0xC74B] != 0)             // validation byte at offset 0x27+stage
         target stays as DI - 1              // valid
     else
         [BP-0x8] = 0xFF                    // invalid, no target
     
     [BP-0x4] = 0x57                        // force loop exit
     
   NEXT:
     [BP-0x4]++
     if ([BP-0x4] < 0x56) goto loop
   
   return [BP-0x8]                          // AX = target_id or 0xFF
   ```

**Interpretation:**
- Story state properties at offsets **0x33-0x55** encode a **target preference sequence** per unit
- Each property byte = `(target_slot_id + 1)`, optionally with bit 7 set
- The `stage_counter` (from `[BP-0x42]` in the combat loop) selects which target in the sequence to use
- Validation byte at story state offset **(stage_counter + 0x27)** must be non-zero for the target to be valid
- Target IDs 0x10-0x20 in the encoded byte → slots 0x0F-0x1F (15-31), covering extended unit pool
- Returns **0xFF** if no valid target found (unit cannot act)

**Combat loop stage counter** (`[BP-0x42]`):
- Increments for each combat sub-phase
- Compared against 0xB (enemy slot count) and 0xC thresholds
- Used as the `stage_counter` parameter to select which target preference to use

#### AI — coverage & gaps (2026-09-28; C8 closed 2026-10-13, see §3.x)

| Aspect | Status |
|--------|--------|
| **Target selection** (`1000:0AB2`, pref table `0x33..0x55`) | ✅ documented here + **code-verified** (§"B2 verification") + implemented (`AiController.SelectTarget`) |
| **Action / range band** (`1000:0934`, returns 0=none/1=short/2=med/3=long) | ✅ §4; used as the unit's act code |
| **Weapon pick** | ✅ §3.1: stage `0xB` = direct idx (leg-actuator bit3×2 → Kick `0x20`, else `0x80`+flag); other stages = `0AB2` head = subphase-th weapon prop −1, bit7 preserved, `0xFF` on ammo/empty; `0x80`-bit routes to `5344` |
| **Movement / approach** | ✅ §3.2: `0971` direction-8 (+`0x240` table) + `2EBB` cursor stepper + dest snapshot/commit + gates; exact fork semantics OPEN (micro-item) |
| **Flee / disengage decision** | ✅ §3.4: player flee isolated (25% `RNG&3==1`, Jenners/arena gates, two `eluded` exits, arena win/lose, pre-combat evade); enemy infantry rout (straggler `>0x19` via `0BB5`, 50% remainder) |
| **Auto-pilot ("computer fights for you")** | ✅ §3.3: `[0x55F2]:0x90` → `1763` → `1631:03AB` does target/weapon/LoS/step/facing + fills `0x3800`/`0x32C6` |

> Enemy AI is now **decided**: the loop consumes precomputed tables (`0x3800` targets,
> `0x32C6` orders) filled by `1631:03AB` (auto) or `1543:0004` (manual); per-stage weapon =
> §3.1 rule; movement = §3.2 mechanism; flee/rout = §3.4. Remaining: one fork-semantics
> micro-item + `3772`/`[bp+6]` enums — see [`WIP.md`](WIP.md) item C8.

##### §3.1 Weapon pick — the per-stage slot `[BP-0x48]` (`GC12.cs`, `1000:45D9`–`4669`)

Two rules, gated on the attack sub-phase `[BP-0x42]`:

- **Sub-phase `0xB` (stage 11):** `[BP-0x48] = idx = [BP-0x2]`, wrapped `−8` if `≥ 0xC`.
  Then `SI = 0x7D·idx` into the acting-unit story record (`[0x5648]:0xC748`): if **bit 3 is
  set in both actuator bytes** `[C748]` and `[C749]` → `[BP-0x48] = 0x20` (**Kick**); else
  `[BP-0x48] = 0x80` and the per-weapon flag `[0x564E]:0xC·idx+0x380B = 0xFF`.
- **Other sub-phases:** `[BP-0x48] = 0AB2(idx′ , subphase)` where `idx′ = idx<4 ? idx : idx−8`
  (`1000:4644`). The `0AB2` **head** (isolated by Ghidra as `FUN_1e31_10a2`, REA `0x1F3B2`,
  file `0x127B2` — the rest of Reko's giant `0AB2` is target-coordinate logic, §4/§5):
  scan record props `0x33..0x55`, count those with `(val&0x7F) ∈ 0x10..0x20`; when the count
  reaches the stage ordinal, return `val − 1` (**bit 7 preserved**, so personal weapons keep
  flowing into the special path); return `0xFF` if stages outnumber weapons or the guard byte
  `story+0x27+stage` (ammo area — cf. `story-system.md` ammo at `+0x27`) is zero. On `0xFF` the
  caller marks `[0x564E]:0xC·idx+subphase+0x3800 = 0xFF`.
- **Routing** (`1000:4669`): `TEST [BP-0x48],0x80` → set jumps to `5344` (special-weapon path:
  Kick `0x20` / `0x80` / `0xFF`); clear continues to the target-alive check
  (`[0x5632]:unit*2+0x406A`) and the `0934(slot,unit)` range call.
- First-pass shortcut (`1000:542B`): `[BP-0x48]` comes precomputed from the unit record
  (`[0x5648]:idx*0x11+0xC5DB`, or `+0xC597` for `idx ≥ 0x10`); idx in `[0xC,0x10)`/`[0,4)` take
  the per-stage recompute instead.

##### §3.2 Movement — direction, step, commit, gates (`GC12.cs` + `GC17.cs`)

- **Direction** `19EF:0971(x1,y1,x2,y2)` (unit→cursor delta, high nibbles masked `&0xF0`,
  dominant-axis `2·|minor|<|major|` tests): builds a bitmask (`8/4/2/1`) and returns
  `AL = [0x1DDC:0x240+mask]` — Direction8 via 16-entry table. Same routine feeds the **facing
  byte** `[unit+0x3920]` when a mech closes to melee (`3c6c` gates, §3.3 tail).
- **Cursor stepper** `0000:2EBB(y,x)`: walks the cursor one step toward `(y,x)` via single-axis
  steppers `1000:B47C/B52B` (Y) and `1000:B5D3/B6B5` (X).
- **Destination/commit**: stage entry snapshots cursor → `[BP-0x2A]/[BP-0x36]` (`1000:53E1`),
  snaps cursor to the acting unit (`53F8`); the validated step commits cursor→unit
  (`1000:5680/5691`), sets moved flag `[BP-0x44]=1`, bumps move counter `[0x562E]:idx+0x78`.
- **Gates**: heat-cap skip (`1000:5390`: `[0x5650]:idx+0x6E` player / `+0x66` enemy vs `0x1E`=30
  → slot `0xFFFF` = sit out); LoS (`1000:160E` → `531F` on blocked); range fork (`1000:469A`:
  `0934<3` → `469F` direction/step/LoS/fire chain, else → `5344` restore-cursor/no-fire);
  infantry skill-match counter (`1000:4778`: def skill `+0x10` == unit `[0x5648]:idx+0xD360` →
  `INC [idx+0xD358]`); stage advance `535A` (sub-phase→`0xC` = next unit via the `5455` scan;
  order-table scan at `5483` skips `0xFF` rows of `0x32C6`).
- ⚠️ OPEN micro-item: the exact approach-vs-adjust semantics of the `469F`/`5344` fork
  (which stages physically close distance vs reposition-restore) needs live cursor values.

##### §3.3 Auto-pilot / AI plan — `1631:03AB` fills the order queue + `0x3800` target plan (verified 2026-12-17)

- Entry `183B:14C3`: if `[0x55F2]:0x90 ≠ 0` ("computer fights for you") → `1763` loop (menu
  skipped once `[bp-6]≠0`) → `151F` unit panel + `1631:03AB(unit, redraw)` (the same call the
  enemy path uses after the `3A42` "computer is currently moving" line).
- **Order queue (`0x2A0F:32C6`, 24 slots × 48 B, stride 0x30):** 12 ×4-byte entries
  `{mode, high, xlow, ylow}` initialized all `0xFF` by `183B:000A` (`3506` = row 12 base;
  `32DE`/`351E` = byte +0x18 of those rows). `03AB` first clears the slot row to FF, computes
  the movement mode (`0x1A`): for mech slots `1` = **Run** when the mech heat byte is 0, else
  `0` = **Walk**; infantry gets `0` Walk. Entry0 is written with the packed destination coords
  `high = ((Y>>12)&0xF)<<4 | ((X>>8)&0xF)`, `xlow = X&0x7F`, `ylow = Y&0x7F`; player manual
  orders use the same 4-byte entry layout in `183B:1C1F(slot, sel)` with `sel` 0=Walk,
  1=Run, 2=Jump (Jump requires `C756 != 0`; C756 is story record `+0x32` = Jump MP, offset verified 2026-12-18). `183B:193B` scans entries to build movement
  path-step rows; `1AE8:0F08` matches destination coords and shifts the row left
  (`+32CA→+32C6`, 44 bytes) as orders are consumed.
- **Target selection (slot-class paired):** `03AB` scans only the opposing class:
  party mechs (0-3) → slots 12-15; party infantry (4-11) → 16-23; enemy mechs (12-15) →
  0-3; enemy infantry (16-23) → 4-11. It skips slots whose `[0x406A]` word is 0 and picks
  the nearest by `1631:0BB5` distance `(max(|dx|,|dy|) >> 1) + min(|dx|,|dy|)` (strict `<`,
  first wins ties). It does **not** scan story properties `0x33..0x55` for target choice;
  that 35-byte crit-band loop is the equipped-weapon entry scan (`0x10..0x20` = weapon
  index+1) used to choose the shortest-band weapon score (`05FC`) and by `10A2`. Exclusions
  `E48E` (candidate 0x0D) and enemy-side `D333/D331+4` are implemented. **No-target edge
  (v28):** `bp-12` is initialized to `0x17` and the wrap test is word compare
  `bp-2 == 0xFFFF` (`83 /7` sign-extends imm8 `ff`; file `0x11C89` bytes `83 7E FE FF`;
  earlier docs misread Reko `0FFh` as 0x00FF), so the wrap happens when no candidate was found
  (`bp-2` still `0xFFFF`); the target slot stays `0x17` and LoS/plan continue against slot
  0x17 while the bp-2/bp-4 destination sentinel remains `0xFFFF`; C already wraps exactly then.
  Original re-wrap is unbounded (after two empty passes scans 0x14..0x1B = slots 20–27 out of
  array and can hang); C bounds the scan to 2 phases and returns -1 (keep guard).
- **Weapon-stage picker (`1631:10A2(slot, stage)`):** scans the `0x33..0x55` crit/equipment
  bytes; for each raw byte with `raw & 0x7F` in `0x10..0x20`, increments match count; on
  `match == stage`, returns `raw - 1` (bit7 preserved) iff `story[slot + 0x27 + stage] != 0`,
  else `0xFF`. **Target plan fill:** for mechs `03AB` clears target row `0x3800+slot*0xC`
  to FF, then stages `0..9` get the selected target where `10A2 != 0xFF`, stage `0xA` stays
  FF and stage `0xB` always gets the target. Infantry (`090B`) writes only stage 0 =
  target. **Heat cap (`0B46`):** if a mech's heat byte ≥ `0x1E`, it overwrites order-entry
  byte0 with `0xFF` and ORs `0x80` into all 12 target cells (row is FF after the clear).
  **Movement destination / order-entry coordinates (verified 2026-12-18; full branch detail
  §3.7):** entry0 coords are not simply the target coords — they are written by either `07A3`
  (direct target coords, or the ±6-adjusted destination from `06DF`) or `08AF` (range-step
  destination from cursor toward target by `k = distance - weapon_score`). `[bp-32]` is
  `1BFE` LoS (1=clear, 0=blocked); `bp-2C` is the weapon range score (`min(2EE6&0xE0)>>3` for
  mechs, `(2EE6>>5)&7` for infantry). The old "best weapon + step-toward-target loop" summary
  was a partial reading; remaining movement/melee details are in §3.7.
- **`03AB` status (updated 2026-12-18, v21–v29):** target scan/wrap/exclusions, range
  score, `1BFE` LoS (called before the ±6 branch; map base from `1DF8`), ±6/range-step
  destinations, `097C` melee, heat cap, target rows, tail `193B` and the no-target slot-0x17
  edge are implemented in `battle_ai_plan_unit`; the round executor
  (`battle_run_round_exec`) is wired. Still open: the exotic wrap extension when no candidate
  is found (`bp-2 == 0xFFFF`; original unbounded re-wrap past 0x17; C bounds to 2 phases) and
  presentation-only branches.
- Manual player units get equivalent rows from `1543:0004` (Use-Weapons handler — target
  table ORs `0x80` ×12, writes `0xFF`/target cells, kill-scan clears).

##### §3.4 Flee, rout, and post-combat resolution (`UNBTECH_183B.asm`, byte-verified 2026-10-13)

**Player flee — handler isolated** (`fn183B_000A` + `14C3` end-counters). `14C3` returns `[bp-2]`
(`176C`): **1 = Flee, 0 = Begin** (Next-Unit at `00C6−3` re-loops instead); player menu
(`00C6=0xA`) ⇒ Flee 8 / Begin 9, enemy menu (`00C6=8`) ⇒ Flee 6 / Begin 7. Caller (`000A:0605`):
arena-box force (`es:[3772]≠0` + outside box → `[bp-0x38]=2`); **flee roll** (`0660`, only when
`[bp-0x38]==1`): `RNG&3; ==1 → escape (25%)`, else `[bp-0x38]=0` → `0x34B8`
`You do not escape! The enemies engage in combat.`; fight-forcers: `[bp+6]≥2` → 0,
Jenners (`3772≠0` + not-exited) → `0x3497` `You cannot escape these Jenners!`. Fled + `[bp+6]>0`
sets `es:[3992]=1`; nonzero `[bp-0x12]` runs the exit chain (`0826→0FFD→102E`).
Exits: flee-success → `12BF` displays the **first** `eluded` (`DS:0x3936`, `mov ax,3936h` at
`183B:12CB`) + `0800:2A4F`, then `0x3954` `You return to where you were…` + cursor restore;
boundary/arena exit (`[bp-0x38]==2`, needs `3772≠0`) → `13E2` displays the **second** `eluded`
(`DS:0x39F7`, `mov ax,39F7h` at `183B:13EE`); arena win/lose (`136D`): `0x398B`
`You should return to base now.` / `0x39AA` `Congratulations! You have won!` / `0x39CA`
`The crowd boos…` — all gated on `es:[014A]≠0` (silent exit when 0). Pre-combat evade gate
(`043D–04B2`): `0x3428` `Engage in combat?` → decline risks `RNG&3==0` → `0x343A`
`You did not evade them!`. Residuals: `es:[3772]` writers, `[bp+6]` arg enum.

**Enemy rout — two infantry paths** (`fn183B_000A`, `0D0E–0EF6`; field battles only:
`[bp+6]==0`, `es:[374C]` armed — set in `03AB` for units `≥0x10`, consumed at `0DB7`):
- **Straggler rout** (`0DB7–0E83`): for each alive infantry slot `0x10–0x17`, distance =
  `1631:0BB5` (`(max(|dx|,|dy|)>>1)+min(|dx|,|dy|)` on unpacked coords; NOT max+min/2; cursor→target
  from stage-0 cell `[55DA]:0xC·slot+0x3800`); **distance > `0x19` (25) ⇒ slot killed**
  (`406A=0`, coords `0xFFFF`), `[bp-0x40]=1` → `0x38BC`
  `Some of the enemy humans have fled!` (`0E89`). Caveat: a `0xFF` stage-0 cell reads garbage
  coords (almost surely >25 ⇒ routs) — as-coded, unconfirmed live.
- **Remainder rout** (`0EB6–0EF6`, only if no `0xC–0xF` mech alive): `RNG&1 → [374C]`; still set ⇒
  `[bp-0x12]=1` + `0x38E0` `The enemy humans have fled!` — 50% all-infantry field rout.
- **Live 2026-10-14** (auto-pilot vs 2 Mechs + 6 humans): `Some…` fired **twice** on separate
  beats, then `The…` once after the mech kill — piecemeal flight across rounds, each overlay
  parking the loop until a Space ack. End state: all 6 infantry gone, 1 mech destroyed,
  other mech presumably fled/offscreen (victory declared).
- Sibling line `0x38FC` `After an invigorating scuffle, you defeated the Kuritans.` (`10CD`)
  confirms the victory chain. Files: `0x38BC→0x3DA6C`, `0x38E0→0x3DA90`, `0x38FC→0x3DAAC`.

---

##### §3.5 Manual player move/attack writers (verified 2026-12-18)

**Move orders — `183B:1C1F(slot, sel)`** (sole caller `183B:14C3` dispatch for menu selections
`<3` on player slots, or enemy menu sel 0; args `[bp+6]=slot`, `[bp+8]=sel`):
- For `slot < 0x0C` only: if `3994[slot] != 0`, clear the slot's full 48-byte `32C6` row to FF,
  redraw via `1774(slot,1)`, then set `3994[slot]=0` (settled lifecycle unknown; no setter found
  in this corpus). Slots `>= 0x0C` skip this clear entirely.
- Slots `>= 4` bypass the 0..3-only checks (`mode==0xFFFF` exit, `sel==2 && C756[slot]==0`
  Jump gate, same-mode exit, confirmation UI) and jump straight to the insertion/cursor path.
- Insertion offset `bp-0A`: scan 4-byte entries `0,4,..,<0x30` for first byte `0xFF`; full row
  stops at `0x30`. Calls `22BC(slot,sel)` (slot<4) or `2474(slot)`, then `193B(slot)` to rebuild
  the path-step row. Cursor loop runs only when `[561A]:3770` movement points != 0: Space/Enter
  exits, arrows move cursor clamped X `0x0D..0x27`, Y `0x00..0x18` (key map via `1E56:0D1D`).
- Final coordinates after `0800:191B(3778-0x1A, 377A-0x0C)`: `hi = ((Y&0xF000)|(X&0x0F00))>>8`,
  `xlo=X&0x7F`, `ylo=Y&0x7F`; entry bytes at `0x32C6+0x30*slot+offset` = `{sel, hi, xlo, ylo}`.
- **Duplicate handling is suppression, not removal:** scans existing entries' `+1..+3` bytes only;
  on match sets `bp-8=0` and writes `0xFF` at the empty slot `bp-0A`, leaving the existing
  duplicate intact and writing no new entry. If row is full (`bp-0A==0x30`) and no duplicate, the
  write lands at `+0x30` (next slot entry 0) — reachability depends on unknown `3994` lifecycle.
  Cursor restored, `1774(slot,0)` redraws.

**Attack orders — `1543:0004(slot)`** (Use Weapons; Kick uses `183B:2231` → `1543:07CB(slot,
0x20, 0x0B)`):
- Clears a 12-byte local weapon list; for `slot < 0x0C` clears `3994[slot]`; `slot >= 4` goes to
  `05FD` (single equipped weapon from `C5DB[slot*0x11]`, stage 0 cell from `3800+slot*0xC`, waits
  key, calls `07CB(slot, weapon, 0)`; no order-queue access).
- Mech path (`slot<4`): scans story crit bytes `+0x33..0x55` (`0x7D*slot`) and stores raw bytes
  whose `raw&0x7F` is `0x10..0x20` into the local list. **Heat cap:** if `story[slot+0x6E]==0x1E`,
  ORs `0x80` into all 12 cells `0x3800+0xC*slot+i` and exits.
- Per-stage loop (`i=0..list len-1`): cell = `3800+0xC*slot+i`; personal weapon (`raw&0x80`) sets
  cell `0xFF` and skips; ammo byte `story[+0x27+i]` (`0xFF`/0 shown as text, else count); if cell
  !=FF and target slot `406A[cell&0x7F]==0` (dead) sets cell `0xFF`; if cell !=FF clears
  consumed bit `cell &= 0x7F`. Stage menu `0B5E(5)` selects stage; confirm sets cell `0xFF` and
  calls `07CB(slot, raw-1, stage)`. **No order-queue access in 1543.**
- **`1543:07CB(slot, weapon, stage)` picker:** global target cursor `[2B20]` initialized `0x0C`
  by `183B:000A`; skips dead `406A`; choice 0 selects → `3800[0xC*slot+stage]=[2B20]` (range
  0xC..0x17); choice 2 clears cell = `0xFF`; choice 1 advances `[2B20]` wrapping `0x17→0x0C`.
  Shared `0x3800` target table is consumed by `1465:000C`; `32C6` order queue consumed by
  `183B:193B` and `1AE8:0F08` (queue shift, reported by executor audit).

**Open/unknown:** lifecycle/setter of `3994`, exact `C756` record field, row-full overflow
reachability; manual C plan representation (move mode+dest vs attack stage/weapon/target) remains
a future btech-c slice; candidate selftest vectors F1-F16 are listed in the 2026-12-18 audit
report (order entry pack `{sel,hi,xlo,ylo}`, dedupe suppression, Jump gate, heat-cap 0x80 OR,
personal/dead/consume cell transitions, picker select/clear/wrap).

##### §3.6 Autonomous round executor — `1465:000C` (`1AE8:000C`) verified 2026-12-18

**Entry:** sole caller `183B:0889` (`call far 1AE8:000C`, arg `[bp+6]=>0`). Saves cursor
`[562A]:A44B`/`[562C]:A44D` to `[bp-3E]`/`[bp-4A]`; clears 24-byte `[bp-78h]` per-slot
accepted-move array and `[562E]:[slot+78h]` indexes.

**Outer pass loop:** `[bp-4]=0..0xB` (12 passes), each guarded by `[5630]:014A != 0` (zero pass
still increments). Per pass:
1. **Movement loop** `[bp-2]=0..0x17` (`100E-11D3`): reads pair
   `path_steps[slot][ [562E]:[slot+78] ]` from `[5634]:40B4` (dx,dy at +0/+1; skip if either
   `0x02` or both zero). Saves cursor, moves cursor to unit pos (`0800:186F` + `0800:191B`),
   calls `1631:16AB(slot, dx, dy, 1)`; if return == 0 accept: sets `moved_any=1`, increments
   `[562E]:[slot+78]`, commits new cursor into unit X/Y (`[5638]:4004`, `[5636]:4036`), increments
   per-slot accepted-step count `[bp+slot-78]` only when dx||dy nonzero (`1984-1985`), updates
   display/facing (`1732`, `[5642]:409A`, `[5644]:3920` from `396C`), restores cursor.
2. **Optional presentation** gated on `moved_any` (`bp-44`: set on pass 0 or accepted move).
3. **Attack loop** `[bp-2]=0..0x17`, inner **stage** `[bp-42]=0..0xB` (`0DDD-0F03`).
4. **Order-queue consume** rows `[bp-5A]=0..0xB` (`0F08-0FF3`): if entry0 mode != FF and
   bytes `32C7..C9` match the unit's packed current X/Y, shift 44 bytes `+32CA → +32C6` (drop
   entry0, advance queue) and set entry11 byte0 at row offset `+0x2C` (`32F2`) to `0xFF`.
   Trigger is coordinate equality only, not a move event.
After 12 passes: `1631:0C63(&[bp-78h])` heat dissipation once.

**Stage consumption (`0DDD-0F03`, verified):** reset `[bp-3A]/[bp-2C]/[bp-6]`, `564A:E484=0`,
`564C:4586=0`; `target = (s8)3800[0xC*slot+stage]`; **heat-cap override**: party mech slot<4
`[5650]:[slot+6E]>=0x1E` or enemy mech 0xC..0xF `[+66]>=0x1E` → target=0xFFFF. `target & 0x80`
→ next stage. Save cursor, snap to actor pos. Slot class fork (4-11/16-23 → equipped weapon
`C5DB[slot*0x11]`/`C597[...]`; mechs continue stage path): stage 0xB mech → if actuators
`C748/C749` both bit3 then weapon 0x20 else weapon 0x80 + cell `0xB` set `0xFF`; other stages
`10A2(mapped slot, stage)` → `[bp-48]` (mapped slot = slot<4 ? slot : slot-8; `0xFF` → cell
`0xFF`, next stage). `weapon & 0x80` → skip stage. Dead target (`406A[target*2]==0`) → cell
`0xFF`, next. `1631:0F24(target_slot, weapon_idx)` returns range band (0 short / 1 medium /
2 long / 3 out of range; not threat class); `>=3` → skip. `0971` direction →
`[bp-58]`; restore cursor via `17BB`; `1631:1BFE` LoS == 0 → skip. Target slot class fork
at `1AE8:0744-0755`: mech targets (0-3/12-15) → `091D` (C Path B hitloc path); infantry
targets (4-11/≥16) → `0758` (C Path A pool/confirm path). On completion calls `12C7`
presentation, sets stage cell `|=0x80`, sets `[bp-42]=0xC` (exit stage loop), clears
`[5676]:3986=0`; dead-target path writes `0xFF` to stage cell; restores cursor; stage++.
`[bp-48]` weapon, `[bp-28]` target, `[bp-30]` TN, `[bp-58]` direction.

**`183B:193B` path builder (verified):** clears `[55D8]:slot*0x18+40B4` 24 bytes to `0x02`;
saves cursor into `[5614]:E486`/`[5616]:E488`; scans order entries as 4-byte cells
`{mode,high,xlow,ylow}` from row start (`bp-20` incrementing by 4; a `0xFF` mode increments
`bp-0C` and the loop exits on the FIRST such FF-mode entry at `1C01` (`bp-0C != 0`), so the
scan stops at the first empty cell; no explicit 0x30 bound if no FF is present). Packed
unpack at `19DC-1A2E`: X = `xlow | (high&0x0F)<<8`, Y = `ylow | (high&0xF0)<<8` (high low
nibble = X bits8-11, high nibble = Y bits12-15). Facing recompute for
`slot<0xC` when `3994`/`3920` conditions hold via `0971`. While `[561A]:3770` MP budget > 0 and
cursor != target and `[0D57E]==0`: call `1631:0006(slot,tx,ty,x,y,0)`, add returned advances
`[561C]:458E/[561E]:4590`, append pair into 40B4, compute tile cost via `[5622]:7AD + [09ED] +
(dy>>1)*0x18 + ((dx-0xD)>>1)`, parity masks `3B12[(dy&1)*2+(dx&1)]` XOR 0xA/0x5 for
cursor-parity cases, cost 1 default / 2 if prop<0x40 and mask set / 3 if `(prop&0xF0)==0x20`
and mask set; subtract from `[3770]` floor 0. As-coded `3920` writeback at exit can clobber
the direction stored earlier (open). `[3994]` = per-slot flag gate for facing recompute /
`03AB` vs `1774`; `[396C]` = weapon→body-part map (stream FD).

**C `battle_run_round_staged` gaps (2026-12-18):** it currently fills target_table from scripted
`BattleOrder plan` and uses `plan.weapon_stats_idx`, `battle_move_toward` one Manhattan step,
Manhattan `range`, no `193B` path build, no `path_steps` pair consumption/`16AB` validation, no
`[slot+0x78]`/accepted-count updates, no order-queue shift, no per-stage heat cap, no `1BFE` LoS,
no `0F24` band, and an extra same-side guard absent in 1AE8. It does correctly model the 12×24×12
pass/unit/stage shape, `0x80` consume, dead-target `0xFF`, one action/unit/pass, stage-0xB
kick/skip, `combat_active` guard, and heat once. Remaining helpers in flight: `16AB`/`0F24`/
`0006` exact semantics; `03AB` movement destination/melee/`1BFE` exact; `3920`/`3994` polarity.

##### §3.7 `1631:03AB` remaining branches — movement destination, ±6 rule, 1BFE, plan fill (verified 2026-12-18)

**Target selection edges:** side split maps enemy slots ≥0xC to 0..0xB with `bp-36=4` then
restores slot before writes. Candidate ranges: party mech 0-3→12-15; party infantry 4-11→
16-23; enemy mech 12-15→0-3; enemy infantry 16-23→4-11. Distance `0BB5(cand x,cand y)` is
measured from cursor `A44B/A44D` (which `03AB` first centers on the attacker via `17BB`) as
`(max(|dx|,|dy|)>>1)+min(|dx|,|dy|)` (NOT max+min/2); strict `<` → first wins ties. Per-candidate exclusions: inactive `406A==0`;
`E48E!=0 && cand==0x0D`; enemy attacker only `D333!=0 && (s8)D331+4==cand`.
**No-target edge:** initial `bp-2/bp-4=0xFFFF`, `bp-12=0x17`; wrap check is word compare
`bp-2 == 0xFFFF` (`83 /7` sign-extends imm8 `ff`; file `0x11C89` bytes `83 7E FE FF`; Reko
printed `0FFh` which earlier docs misread as 0x00FF). With no candidate `bp-2` stays `0xFFFF`,
so wrap executes and LoS/plan run against slot 0x17. Original re-wraps unbounded: after two
empty passes it scans 0x14..0x1B (slots 20–27 out of array) and can hang; C bounds to 2 phases
and returns -1 (keep guard). Reachability/intent open.

**Destination/order-entry computation (bp-2/bp-4 destination, bp-1E/bp-26 stepping pos):**
- ±6 branch `06DF` runs only for infantry (slot 4-11/16-23) whose target is mech-class
  (target<4 or 12-15): sets `3992=1` if slot<0xC else 0, `374C=1` if slot≥0x10; reads cursor
  into bp-1E/26; for each axis, if cursor > target sets dest = cursor + 6, if cursor < target
  sets dest = cursor - 6, equal stays; carry fix on low-byte bit7 (x +: +=0x80; x −: &=0xF7F;
  y +: +=0xF80; y −: &=0xF07F); then zeroes bp-2C/bp-32. (As coded this puts the destination
  six tiles on the far side of the cursor from the target; intended semantics open.)
- Range score `bp-2C`: mech slots 0-3/12-15 scan own story `+0x33..0x55`, for raw&0x7F in
  0x10..0x20 take min `(weapon[0x2EE6 + 0x11*raw] & 0xE0)`; none→0 else `>>3`. Infantry use
  `weapon idx = C5DB[slot*0x11]` (C597 if slot≥0x10), score `(2EE6[idx]>>5)&7`.
- `1BFE(slot,target,targetX,targetY)` returns 1=clear, 0=blocked. **Call order verified
  live 2026-12-18:** range score is computed first, then `1BFE` is called unconditionally at
  `06A5` **before** the class ±6 block; the ±6 branch then zeroes `bp-2C`/`bp-32` (so LoS map
  base still updates for infantry→mech). **Branch `0797`:** if bp-2C==0 → `07A3`; else if
  1BFE!=0 (clear) → `07EB`; else (blocked) → `07A3`.
- `07A3`: writes entry0 `{bp-1A, hi=((y>>12)&0xF)<<4|((x>>8)&0xF), x&0x7F, y&0x7F}` directly
  from bp-2/bp-4 (target coords or ±6-adjusted dest).
- `07EB`: if octile distance `bp-0A <= bp-2C` → no write (entry0 remains FF); else set
  bp-1E/26 = cursor, per-axis step sx/sy ∈{-1,0,+1} from **unsigned** word compare of packed
  dest vs cursor (computed once), then do-while `k = bp-0A - bp-2C` steps (edx=old dist, dec
  dist, step while old > score); each step adds fixed sx/sy with carry fixes (x s=-1 → &=F7F,
  s=+1 → +=0x80; y s=-1 → &=F07F, s=+1 → +=0xF80); after loop `08AF` writes entry0 from final
  pos. Back-edge does not recompute direction; mixed-axis targets overshoot (as coded).
  Packed: X word = xlo | ((high & 0x0F) << 8) (X bits8-11 in high&0x0F), Y word =
  ylo | ((high & 0xF0) << 8) (Y bits12-15 in high&0xF0); unpacked logical X = (Xword>>8)*0x80
  + (Xword&0x7F), Y = (Yword>>12)*0x80 + (Yword&0x7F) (base-128 encoded; carry fixes keep
  bit7 clear, e.g. 0x007F+1 -> 0x0100).
- **`1BFE` ray march:** origin=cursor; special `E48E!=0 && target==0xD` returns 1. **1DF8 base
  recompute:** `1BFE` calls `207F:1314(cursorX,cursorY)` then `207F:1DF8` before the E48E
  check; `1DF8` sets `[09ED] = xt + 24*yt`, `xt=((A44B&0xFF)>>1 & 7)+2`,
  `yt=((A44D&0xFF)>>1 & 7)+2`, and also `[09EF]=xt`, `[09F1]=yt*24`. **`1314`/`13D9` rebuild
  the entire 24×24 map-property window** at `1DE9:7AD..9EC` from the 3×3 grid of 8×8 tile
  blocks around the cursor block (`blockX=(A44B&0xFF)>>4`, `blockY=(A44D&0xFF)>>4`, calls
  `13D9` for `(x±1,y±1)`); `13D9` writes each 8×8 block (row stride 0x18) from static map-seg
  sources: block grids `0x424`/`0x664` (grid2 = grid1 + `0x240`), pattern template at
  `0x0C1D + grid1*64`, lookup tables `0x211D`/`0x213D`, block `0x209D`, scratch `0x20DD`;
  `13D9` returns `grid1|grid2` stored at `07A4..07AC` (also `0272/0273`). The `7AD` window is
  therefore **dynamic per cursor block**, not static terrain (live capture v2: cursor blocks
  `(1,3)` vs `(1,4)` change ~494 window bytes; C port matches live snapshots 0/576 diffs).
  Tile index base is `[5586]:[09ED]+0x96`; start check direction `0971(cursor,target)`; blocked if
  `t0150 <= [5588]:[idx+0x7AD]` returns 0. Ray march rotates old dir toward new by ±1
  (`diff&7<5`→+1 else −1), steps via DS tables `328A` dx / `329A` dy with `32AA`/`32BA` bit7
  carry fixes, tile index advances with `32CA[dir]` on y-parity flip and dx on x-parity flip;
  blocked tile snaps pos to target and returns 0; reaching target returns current result
  (started 1). No iteration cap. Tables `328A/329A/32AA/32BA/32CA` are pinned in
  `fixtures/unbtech_exe.json` (`DS_328A_1BFE_dx` ... `DS_32CA_1BFE_rowstep`): dx
  `[0,1,1,1,0,-1,-1,-1]`, dy `[-1,-1,0,1,1,1,0,-1]`, xcarry `[0,128,128,128,0,-128,-128,-128]`,
  ycarry `[-3968,-3968,0,3968,3968,3968,0,-3968]`, rowstep `[-24,-24,0,24,24,24,0,-24]`.

**Plan fill / heat cap (confirmed):** infantry 090B writes only `3800[slot*0xC+0]=target`
(0xFF if enemy D333/D331 special) and skips 10A2/heatcap. Mech path clears row 0..0xB to FF,
reads heat `[5598]:[slot+0x6E]` for slot<0xC else `[slot+0x66]`; if ≥0x1E signed → 0B46 sets
`32C6=FF` and ORs 0x80 into all 12 cells (row already FF → no-op), leaves 32C7..C9 intact
(coords preserved). Otherwise stages 0..9 = target where `10A2(slot',stage)!=0xFF`
(slot'=slot<0xC?slot:slot-8), stage 0xA stays FF, stage 0xB=target. `10A2` scans 35 crit
bytes, counts raw&0x7F in 0x10..0x20; on count==stage returns raw−1 (bit7 preserved) iff
`story[+0x27+stage]!=0` else 0xFF. `1BFE` uses external 0971, tables/DS bases, and
`1314`/`1DF8`; the 1DF8 `[09ED]` base formula is verified and modeled in C
(`battle_map_update_base`).

##### §3.8 Executor helper predicates (`16AB`, `0F24`, `0006`, MP budgets, 193B edges) verified 2026-12-18

- **`1631:16AB(slot, dx, dy, flag)`** — movement-step blocker, NOT a target selector (`dx`/`dy`
  dead, never read). Class dispatch: mech slots 0-3/12-15 → 1864, infantry 4-11/16-23 → 16D2.
  *Mech path*: unpack cursor X+1 (`inc`+carry), scan 8 mech slots 0-3/12-15 (alive, self
  excluded, same Y exact, `abs(unpack(Xunit+1)-unpack(cursorX+1)) < 3`); if none, scan 8
  same-side infantry slots (4-11 for party mech, 16-23 for enemy mech: alive, same Y,
  `abs(unpack(cursorX)-unpack(Xunit)) < 2`); if still none and `flag!=0`, attack branch flips
  group 4↔0x10 and scans opposite infantry slots (alive, same Y, `abs(unpack(cursorX)-
  unpack(Xunit)) < 2`), killing every match: `406A=0`, `409A=0x7E`, `D55E=0`,
  `C623[rec]=0`, `C614[rec]=0xFF`, and `014A=0` iff `rec<2` (rec = infantry record index:
  slot-4 for 4-11, slot-8 for 16-23); branch does not set found/exit and returns 0. *Infantry
  path*: exact-position occupancy scan slots 4-11 and 16-23 (self excluded, no alive check;
  dead slots normally have FFFF coords); then scan mech slots 0-3/12-15 (no alive check, same Y,
  horizontal `tx±1`/exact equal via `191B` packed X compare) → found; no attack branch on this
  path. Returns `AX=[bp-6]`: 1 blocked / 0 clear. `1AE8:1037` treats return 0 as accepted.
- **`1631:0F24(target_slot, weapon_idx)`** — **range band** (not threat class): reads target
  packed X/Y (4004/4036) and cursor A44B/A44D; `0BB5` unpacks both (`X=((w&0xF00)>>1)|(w&0x7F)`,
  `Y=((w&0xF000)>>5)|(w&0x7F)`) then octile `(max>>1)+min`. For mech-class target (`<4` or
  `0xC..0xF`) with `dist>3`: if cursorX<targetX → targetX-- (`low&0x80` → `&=0xF7F`); then if
  cursorX>targetX (reloaded) → targetX++ (`low&0x80` → `+=0x80`); if cursorY<targetY →
  targetY-=2 (`low&0x80` → `&=0xF07F`) (never +2). `dist=0BB5`; `band=3`, if
  `weapon[+0x0F] > dist` → 2; `M=weapon[+0x0E]&0x1F`, `S=weapon[+0x0E]>>5`, multiply both by 3
  unless `weapon[+0x0C]&0x80` or weapon==0x20; if dist<M →1, if dist<S →0. Returns 0 short /
  1 medium / 2 long / 3 out-of-range; `1AE8` skips if >=3. Inputs: target pos, cursor, weapon
  record only (no 0x3800/2D1A).
- **`1631:0006(slot, tgt_x, tgt_y, cur_x, cur_y, anim)`** — one step chooser. Optional facing
  animation (`[315A]`/`[315C]`), reads facing `3920[slot&0x7F]`; selects direction via `0971`
  with turn-lerp (`diff&7<5` → +1 else −1); loops k=7..0 over direction table `310A`, computes
  candidate X/Y from tables `311A/312A` + carry fixes `313A/314A`, tile index
  `(ty>>1)*0x18 + ((tx-0x0D)>>1)` with parity adjustments; rejects blocked tile
  (blocked iff `7AD >= 0150`; passable iff `7AD < 0150`); for mechs rechecks parity-adjusted
  neighbor; if `slot<0x80` temporarily sets
  cursor (`A44B/A44D`) and calls `16AB(slot,dx,dy,0)`; blocked and at target sets `[558C]:0D57E=1`;
  on success stores candidate into `E486/E488`, facing `3920`, and advances
  `[557C]:458E = dx`, `[557A]:4590 = dy` (read via `[561C]/[561E]`). No return contract (AX
  happens to be dy); no map-extent bounds check.
- **`183B:22BC(slot, mode)`** — mech MP: clears `4592`/`377C`; base `C755[0x7D*slot]`; mode 2
  (Jump) uses `C756`; else actuator bytes `C748/C749`: neither bit8 → mp=1 + flag, not both →
  mp>>=1 + bit0; per clear bits 4/2/1 subtract 1 each with floor 1 while flag; subtract
  `heat[slot+6E]/5` (store in `4592`); mode1 adds 50% + bit0; heat==0x1E → 0; clamp ≥0; no
  upper clamp. Mode 0=Walk,1=Run,2=Jump.
- **`183B:2474(arg)`** — infantry MP: set 6; if `arg>=0xC` flat 6 (clamp 8); else
  `arg-=4`, `mp=(3*(s8)C616[arg*0x11])>>2`, floor 3, halve if `(s8)C621[arg*0x11]>1`, cap 8.
  **Call-arg mapping matters:** 03AB calls `2474(local+bp36)` → party infantry slots 4-11 pass
  arg 4-11 (record arg-4 = slot-4); enemy infantry slots 16-19 pass arg 8-11 (record
  arg-4 = slot-12); slots 20-23 pass arg 12-15 → flat 6. 183B:000A pre-loop calls with party
  slots 4-11. C `battle_mp_budget` mirrors this with staged `inf_move_mp`/`inf_armor`.
- **`183B:193B` edges:** **no 0x30 bound** on order-row scan (exits on the FIRST FF mode entry,
  or MP<=0 / cursor==target / 0D57E; a 12-entry non-FF row + MP>12 reads next slot's row);
  accepted-step write to `40B4` at
  `slot*0x18+offset` is also unbounded (step 13 overwrites next slot's row); `[3920]` is loaded
  at entry and written back at exit on non-FF finish, potentially clobbering `0006`'s facing
  update if `[55E4]` aliases `[5578]` (live pointers 55E4=5578=0x2A0F → alias). 193B does not
  initialize `[561A]:3770`; callers run 22BC/2474 immediately before it. Facing recompute when
  `slot<0xC && 3994[slot]==0` or entry facing==0xFF calls 0971(step_cursor, target). Trace coords
  start fixed `(0x1A,0x0C)` and advance by each 458E/4590 step; tile lookup adds `[09ED]` +
  formula index into `7AD`; cost rules `prop<0x40 && prop&mask` →2, `(prop&0xF0)==0x20` →3,
  Jump mode skips cost.

##### §3.9 Ring 5d-b C autonomous executor (implemented 2026-12-18; open simplifications)

- **`battle_build_path(b, slot)`** (193B full port, §3.12): clears `path_steps[slot]` to 0x02;
  centers cursor on unit; computes MP via `battle_mp_budget` (22BC/2474 mapping); scans order
  entries until first FF; facing recompute via `battle_dir8`; `battle_step_0006` with 310A–314A
  tables; trace origin `0x1A/0x0C`; tile lookup `props[base+idx]` with 3B12 masks/XORs and
  cost 1/2/3; MP floor 0; facing writeback quirk. **Cross-row edges (v29):** original order
  scan has no `0x30` bound and path writes have no `0x18` row bound (file bytes `0x15166` /
  `0x152BF`), so a full order row reads the next slot's row and step 13 overwrites the next
  slot's path row; C models both inside the contiguous `order_queue[24][12][4]` /
  `path_steps[24][24]` arrays and guards at the array end (original would touch following
  runtime globals with a layout not reproduced by C).
- **`battle_round_begin(b)`** (1AE8:0034): clears `path_index` and per-call `round_count`
  for all 24 slots at every round start.
- **`battle_consume_ammo(u, stage)`** (1AE8:0239-0297): mech slots (party 0-3, enemy 12-15),
  stage < 0xB, decrement `ammo_stage[stage]` unless 0xFF. **Both bases verified statically
  (v27):** player `add ax,0xC74B` at file `0x164CE` (bytes `05 4B C7`), enemy
  `add ax,0xC363` at file `0x16500` (bytes `05 63 C3`); because
  `0xC363 = 0xC74B − 8·0x7D`, enemy slots 12-15 resolve to
  `0xC724 + (slot−8)·0x7D + 0x27 + stage` = story slots 4-7 at `+0x27+stage`, exactly the
  staged `ammo_stage[]` field loaded by `battle_setup_story`. Struct-layout offset audit
  (`+0x27..+0x32` vs actuator/crit listing) remains separate/open in §19.
- **`battle_fire_shot_exec(...)`** (1AE8:0297-0321): same resolution core as `battle_fire_shot`
  but TN uses the `0F24` range band as base `band*2+4` (kick still `3 + popcounts`), actuator
  bytes +0x24/+0x25 for kick popcounts, and the target unit's accepted-step `round_count` for
  the DS:2D1A target-movement addend (`combat_target_move_tn`). Public `battle_fire_shot` keeps
  legacy staged `(a->action, kb=0, a->skill)` inputs so the 209-record corpus/selftests stay
  byte-identical.
- **`battle_run_round_ai` / `battle_run_round_exec`**: `_ai` does `battle_round_begin` +
  `battle_ai_plan_all` + build paths; `_exec` (v24) runs only `battle_round_begin` + shared
  core on the prebuilt plan/paths (1AE8:000C entry contract). 12 passes with `[0x14A]` pass
  guard and per-unit `[0x14A]` guard in the attack loop; movement consumes pair at
  `path_index` (skip 02/00), uses `battle_coord_step` (0800:191B packed carry) +
  `battle_move_blocker_16ab(flag=1)`, updates x/y, increments `path_index` and `round_count`
  on non-zero step; attack loop per slot/stage reads `target_table`, signed heat cap override
  (party mech<4 / enemy mech 12-15 heat>=0x1E as s8), skips bit0x80, dead target→cell FF,
  mech stages except 0xB use `10A2` picker (FF→cell FF; stage 0xA also goes through picker,
  kick actuator bit3 gate at 0xB), infantry equipped weapon (`unitrec record+0x0B` window),
  range band `>=3` skip stage (cell unchanged), **1BFE LoS with cursor snapped to attacker**
  (blocked skips stage, no ammo/RNG), ammo decrement then `battle_fire_shot_exec`, cell
  `|=0x80`, one action/unit/pass; Path A kill cleanup (1AE8:1B15); order-queue consume rows
  0..0xB; after 12 passes `battle_dissipate_heat` (clears 0x80 marks per 0FAE:0C63).
- **`v18_ai_round` / `v19_executor_semantics` / `v20_manual_plan` / `v21_map_los` /
  `v22_step_path` / `v23_planner_dest` / `v24_live_round4`** selftests cover
  plan/path/movement/fire/cleanup, per-call round_count reset, ammo decrement/depletion, exec
  TN band + 2D1A ladder + kick popcounts, signed heat-cap edge, manual writers F1–F16,
  dir8/unpack, 1BFE L1–L7, 1DF8 base vectors, 0006 S1–S4/S8, 193B cost/mask/jump/FF-scan/
  facing, live GAME5 order/target replay (slot0/1 + infantry ±6), 03AB 1BFE-before-±6,
  Path A kill cleanup, executor LoS block, ±6 carry, 0F24 packed nudge, 16AB
  occupancy/adjacency/attack. Scripted `battle_run_round_staged` unchanged (209/209 corpus).
- **Full Ring 5d-b planner/executor port (v21–v23):** `battle_dir8` (207F:0971 + directory
  table file `0x1FD00`), `battle_unpack_x/y`, `battle_map_prop`, `battle_los_1bfe`,
  `battle_step_0006`; `battle_move_blocker_16ab` exact occupancy/adjacency/attack; `battle_ai_
  plan_unit` full 03AB destination (range score weapon table raw index, ±6 branch, 07EB
  range-step, LoS branch, melee 097C, heat cap, target rows, tail path build); `battle_range_
  band` packed 0BB5 + 0F24 nudge; `battle_distance_octile` packed unpack; executor movement
  uses `0800:191B` packed carry step + 16AB flag=1. `combat_weapons` regenerated from live
  `DS:0x2ED8` 33×0x11 table (names Cudgel..Kick, index32 Kick dmg10).
- **Open approximations (updated 2026-12-18, full-loop audit fixes):** `1BFE`
  `1314`/`1DF8` map side effects and 1AE8 facing animation stream are modeled; v27–v29
  closed C363/no-target/193B-in-array. **v30:** Path B hit-location row `[2D11][link-dir]`
  + 45B6 fallback (`battle_hitloc_row_live`, `battle_sync_link45b6`); pilot skill subtraction
  (`1AE8:071B-0747`); weapon +0x0D heat byte; dead slots clear x/y FFFF. **v31 (full-loop
  audit):** `battle_post_round_rout` implements `183B:0D6D..0ED2` — after `1AE8:000C`
  returns, enemy-active scan, `[374C]==0` skip, enemy-mech branch clears `[374C]`, otherwise
  exactly one `19FC:0BC0` draw (`[374C]=draw&1`, odd = "enemy humans fled" → wrap-up);
  `1AE8:1E28-1E34` clears actor-only `396C=FF` after `battle_sync_link45b6`; enemy planning
  clears `[374C]` (`183B:082F`). Full-loop tracked fixture `full_loop_game5_v1.json` now
  matches live **strictly** (plan + 4 rounds + wrap + 32AE/3750/45CE/4554/map_base every checkpoint, 0 known-open notes, 10 negative controls).
  **v32:** `battle_present_0e4b(b,cursorX,cursorY)` implements the verified `0800:0E4B`
  cache update (clears `visible`/42F6; infantry 4..11/16..23 then mechs 0..3/12..15; exact
  high-byte/broad windows; DS:0x372 mask table and DS:0x364/0x39E 29-word tables for rx
  0x0B..0x27; writes 32AE `heat_vis`, 3750 `heat_range`, mech `mech_row_above`/45CE and
  `mech_y_parity`/4554; dead slots retain stale; alive offscreen mechs clear 45CE/4554 before
  range rejection; `d346` gate; raw/props bounds guards; live ev193 all 24/24/16/16 values
  match). Selftest `v32_present_0e4b`. **v33 (`abe31b5`):** wired into executor movement
  (`1AE8:11DF-1286`: `moved_any`, 17BB cursor center `C620<8?C620:4`, 1314 rebuild, 1ECE(0)
  window save, 18EF base, 0E4B) and post-shot (`1AE8:12C7 -> 1631:1F09`: 1ECE(1) restore,
  cursor center, 18EF base, 0E4B before kill coord clear); `c620`/`combat_graphics` defaults
  live values, `map_window_save` 0x240 staging; selftest `v33_present_wiring`. Full-loop
  fixture updated with `4554_hex` (127,085 B, sha `4bccfb90…`); comparator strict-gates
  32AE/3750/45CE/4554/`map_base` at every checkpoint with 10 negative controls. **T3
  ledger/replay (2026-12-18, closed 2026-12-19):** `BattleDrawLedger` instruments all 1AE8
  inline draw sites (raw 0BC0 advances incl. rejections) + `battle_fire_shot_replay
  (tn_override)`; `round_ledger.py` matches live4 round totals and every per-shot sequence
  exactly — round2 `[9,12,13]` with `present_48b7` modeled at `1AE8:1AD6` (`d1acfad`,
  0 known-open, 4 negative controls; the old known-open allowance removed);
  `live_shots_diff.py` routes all 141 live records (120 routed, 18 partial, 3 unroutable,
  0 hard mismatches; after immutable overlay shots-v1.normalize.json (067ad12) 4 explicit
  known-open notes (2 dr2b + 2 QLESS), 7 controls). **Combat audit
  2026-12-19:** A8 `1000:521D→5847` = `1465:12C7` (file `0x17547`): `1AD6 -> 0800:48B7`
  (`play_anm`; entry `0800:4900` unconditionally consumes 1 raw `0BC0` byte) once per shot
  when hit ∧ widx>=7 ∧ target visible `42F6[target]!=0` ∧ `[BP-0x24]!=0` (`[BP-0x24]=1` widx
  0x0A/0x0B & target `<4` or `0xC..0xF`; `=4/7` party firer widx 0x0F..0x12 with D55E 0/!=0;
  `=3` enemy firer target slot 0 & D55E!=0). Implemented as `battle_present_anm_index` +
  `battle_present_shot` raw draw (`BATTLE_DRAW_PRESENT_48B7`, v35). Post-`12C7` return
  `0D39`/`0D6E` (outer `1AE8:000C`) each 1 raw draw at most one/shot (full block 0..2; first
  clears 0x4586), modeled by `battle_present_post_shot` with `0BA4/0C71` setter + `0D76`
  clear (`2a577ca`; gates do not fire in live4).
  `1E52` tail is in `1E46`, not `12C7`. **`1AE8:1D0C` E48E branch** = `call 0E4B`
  in room/dummy block `1C9A..1D58` (E48E!=0, target 0x0D, dummy flag): 0 RNG; state/UI writes
  (story 0x7D copies, cursor/UI words 0x02A0/0x27E8, 392E/397A=4, 4086/4088=1, E48E=0,
  D32F=1, 4020..4054 words, window 4) — modeled v38 `battle_present_room_dummy`. **Presentation-
  only:** `240B`/`06C3`/`324C`/`327C`/`17BB`/`1ECE`/`1314`/`18EF` carry no RNG and no gated
  state; `09ED` write modeled/gated exact. **0FAE:0C63 trailing loop 0EA5-0F1F implemented
  (v36, 44c06cb):** for i=0..15 empty C614 records (`byte0==0xFF`), unit=i+4 (+4 if
  >=0xC); if i!=0 set x/y=FFFF; if unit>=0x10 set D55E=0xFE; if i==0 set D55E[4]=0x96
  (`battle_clear_empty_c614` appended to `battle_dissipate_heat`; C614 read-only, occupied
  records skipped). **Outer post-shot + E48E implemented 2026-12-19 (`dc9f9a2`, v37/v38):**
  `battle_present_post_shot` (1AE8:0D09..0D76): if flag_3986!=0 clear flag_4586 and call
  48B7(0x10,0) when 2E3A!=0 unless target 0x0D && E48E!=0; then if flag_4586!=0 &&
  (s8)C620==mapped story idx (Path A target-4|−4 if >=0xC; Path B target|−8 if >=0xC) &&
  2E3A!=0 call 48B7(5,0) — each entry 1 raw draw, at most one unless 3986 clear. E48E room
  branch `battle_present_room_dummy` (1C82..1D58; guard dummy arg7!=0, E48E!=0, target 0x0D):
  17BB/1314/1ECE/18EF/0E4B(1D0C)/06C3, 0x7D copy to story slots 6/7 ([5648]:CA12/CA8F) from
  staged room_story_src (**[569A]:0x65B resolved M3.2b `3a23991`** — see below), 40A8/A9=0, D56C/D=0, 392E/397A=4 & 392F/397B=0,
  stream 0x02A0/0x27E8 both, 4088/4086=1, E48E=0, D32F=1, 4004 slots 14/15=0x097D, 4036
  slots14/15=0x8030/0x8070, window 4; 0 RNG, 0E4B called once. **Combat audit slice landed
  2026-12-19 (`2a577ca`, v35/v37/v39/v40):** `battle_apply_damage_loop` sets `flag_3986`
  on exact-consume/overkill loc 0x1C/0x21 (`1AE8:0BA4/0C71`), `battle_present_post_shot`
  clears it at the `1AE8:0D76` point (after 0D39/0D6E, before stage advance; kill-clear
  preserved), `battle_present_shot` snapshots `42F6[target]` before `0E4B` and gates `1AD6`
  on the stale value, `1E46` tail appends marker 0x7C to mirrored ring arrays
  `marker_d457/d497/d4d7/d517` (`battle_marker_append`, target + Path A (-1,0) / Path B
  (0,-1) with `&0xF7F`/`&0xF07F` normalization; roll 5..9 no-op; no extra RNG), and
  `combat_text_to_stats[0x1C]=0x1D` skew pin corrected. **M3.2b `3a23991`: room source
  `[569A]:0x65B` resolved** (DS:0x569A file 0x3F84A = 0x27E8, same as DS:0x54F2 file 0x3F6A2
  and far ptrs DS:0x2DF8; runtime 0x2965; `0x65B = 0x2F0 + 7*0x7D` = URBANMECH template, EXE
  file 0x2B8DB FNV-1a32 `0824F0ED`; `room_story_src` default URBANMECH); **marker 0x7C
  resolved:** 27C9 packs D497=(x|y)>>8, D4D7=x&0x7F, D517=y&0x7F; 2A93 unpacks; 2AF7/2B0C
  toggles bit0 when `(id&0x7E)==0x7C` → two-frame impact animation; **40A2 write-only** (below).
  OPEN: C620 alias b->c620 vs infantry_records[0][0xC] (alias proven statically, writer
  semantics open), staged dummy_flag live writer (0CAF), 40A8/A9 slot inference. Remaining
  opens: `D55E` staging (clip
  identity only; needs live capture), exotic no-target wrap (C guard; original unbounded),
  193B past-array-end (C guard equivalent for reachable states), tail scratch-gate
  attribution, 16AB presentation (`1E56:0281(4)`, `0388`, `1DAB` name/`DS:0x31A6`,
  `19BF(0x12)`, `1DCC` delays, `183B:27C9`), manual redraw.
  C order-entry packing is `((y>>12)&0xF)<<4|((x>>8)&0xF)`.

##### §3.9b Combat audit 2026-12-19 — remaining opens decoded

- **`3986` writers (exhaustive, only 4 sites; `[5676]:0x3986`, shared `[5648]`/`[556C]` segment
  `0x2892`; EXE file refs given):** `1AE8:0BA4` (EXE 0x16E24, store 0x16E28) sets when damage
  exactly consumes a location `[bp-0x60] == 0x1C or 0x21` after `[bp-0x7C] == C724[loc]`;
  `1AE8:0C71` (EXE 0x16EF1, store 0x16EF5) overkill path when old location `[bp-0x52] != 0`,
  `[bp-0x7C] -= [bp-0x52]`, location zeroed, loc `0x1C/0x21`; `1AE8:0D76` (EXE 0x17015, store
  0x17019) **unconditional clear** after post-shot draws before stage advance; `1543:0B1A`
  (EXE 0x11358) kill cleanup `4586=0; 3986=0` (already modeled). Consumer `1AE8:0D01..0D6E`:
  `3986!=0` clears `4586=0` first, then `48B7(0x10,0)` if `2E3A!=0` and not(target 0x0D ∧
  E48E!=0); the second gate `4586!=0 ∧ C620==mapped_target ∧ 2E3A!=0` -> `48B7(5,0)` can
  never follow a first-gate draw; each entry consumes one raw `0BC0` byte. **C implemented
  `2a577ca` (v39):** `battle_apply_damage_loop` sets both cases, `battle_present_post_shot`
  clears at 0D76, kill clear preserved. White-box vectors: structure[0]=2 code 0x1C pool 2 ->
  flag 1/struct 0/kill 0; structure[5]=1 code 0x21 pool 3 -> flag 1; structure[0]=0 code 0x1C
  pool 5 -> flag 0; structure[1]=2 code 0x1D pool 2 -> flag 0; structure[0]=5 code 0x1C pool 2
  -> flag 0/struct 3.
- **`42F6` stale-vs-fresh read order (verified):** only writer `0800:0E4B` (clear EXE
  0x4296/0x5965; set 0x43C6/0x46AB/0x5A57; `[567E]`). In `fn1AE8_12C7` the `1A25` gate at
  EXE 0x17CAC reads `42F6[target]` **before** the refresh `1A8D` at 0x17D0D; the `1AD6` draw
  (0x17D56) is gated only by `[bp-0x24]`. Other reads: 0x17764, 0x17907/0x17912/0x17920,
  0x1798A; refreshes at 0x17772/0x17BCA/0x17D0D/0x17D63. **C implemented `2a577ca` (v35):**
  `battle_present_shot` snapshots `42F6[target]` before `0E4B` and gates `1AD6` on the stale
  value. Discriminating vector: units 0/1/12 at 0x020C,0xC037 / 0x0213,0xC03E / 0x020F,0xC043,
  props 0x11, c620=0, attacker 1, target 12, widx=0x10, hit, d55e[1]=0, stale visible[12]=0 ->
  post-refresh visible[12]=1 (fresh draws 1; stale snapshot draws 0). Live4 has no
  discriminating shot (solid strict either way). **`D55E` staging stays OPEN:** only read for
  clip identity at 1AE8:1623/1639 (EXE 0x178AA/0x178C0); kill block writes D55E[target]=0 later
  (~0x17DE3); fixture has no D55E field; clip 4/7 vs 3/0 may be wrong -> needs live capture at
  1A25/1AD6 with party energy shot + non-zero D55E[firer].
- **Tail `1E46` (verified deterministic):** `fn1AE8_1E46` at EXE 0x180C6: one `0800:19DD` 2D6
  (0x180D2; C already consumes dice); roll 5..9 no-op; else `183B:27C9(0x7C,x,y)` at EXE
  0x18127 with x/y = unit coords + pushed deltas (`{0,0xFFFF}` from 0839, `{0xFFFF,0}` from
  0A99) normalized `x &= 0xF7F`, `y &= 0xF07F`; no further RNG; marker write only.
  **C implemented `2a577ca` (v40):** `battle_marker_append` mirrors
  `D457/D4D7/D517/D497/D557` in `BattleState.marker_d457/d497/d4d7/d517/marker_d557`;
  Path A (-1,0) / Path B (0,-1); marker id 0x7C meaning and D497/D517 tier semantics stay
  OPEN; tail scratch-gate attribution OPEN.
- **Static facts:** `[55D8]:0x40B4` path array ends at 0x42F4, immediately followed by
  `[567E]:0x42F6` visibility (same link segment 0x2892; slot 23 abuts, 14th pair unreachable);
  `C614 + 0x0C == C620` (record byte 0x0C is literally C620 — alias statically proven; unifying
  C fields semantics still open); SRM2 text index `0x1C -> stats 0x1D` (record 0x1C is LRM20;
  `combat.c` comment/pin fixed `2a577ca`; full 33-entry skew pin).
- **Must not change without live capture:** D55E staging/clip identity, C620/infantry_records[0][0x0C]
  writer unification (M3.2b closed `[569A]:0x65B` = URBANMECH template as above), unbounded 193B
  path/order overruns, no-target re-wrap past 0x17, E484 0x1F/0x20 continuation.

##### §3.10 Live golden capture — GAME5 AI plan + executor round (2026-12-18)

Tracked fixture: `fixtures/runtime/ai_round_game5_v1.json` (manifest required).
Capture: Spice86 MCP rig, EGA adapter 3 / drive 3, GAME5 slot Five, encounter
`Attacking force: 3 humans`, manual mode `[0x2A0F:0x0090]=0`, RNG pinned to
`04 03 02` (readback verified). Units at battle start: party mechs slot 0
(Chameleon) at `0x0215,0xC03A`, slot 1 (Commando) at `0x0215,0xC040`; enemy
infantry slots 17/20/22 at `0x0224/0x0225/0x0226,0xC046` (packed words at
0x2A0F:0x4004/0x4036). Party plans were generated with the Computer command
(`03AB`); Begin fight called `03AB` for planned units and then `1AE8:000C`.

**Live code addresses** (prologue byte-signature search; this run maps code
segments `link - 0x683`, verified by `read_memory`; the standard mapping formula
does not hold for these segments in this rig run): `1631` module base linear
`0xFAE0` (`0006`=`0xFAE6`, `03AB`=`0xFE8B`, `1BFE`=`0x116DE`), `1AE8` module
base `0x14650` (`000C`=`0x1465C`), `183B` runtime segment `0x11B8`.
Breakpoint call trace (round 1/2): `03AB` slot 0 and slot 1 (return
`0x11B8:0x07CB`), enemy slots 17/20/22 (return `0x11B8:0x14B2`), then
`1AE8:000C` (return `0x11B8:0x088E`). Round-2 pre-loop re-called `03AB` for
slots 0, 1 and enemy slot 20 only (slot 17 dead; slot 22's rows stayed stale
but executor still consumed them).

**Observed plan (round 1 executor entry; RNG unchanged `04 03 02` — planning
consumes no RNG):**
- slot 0: target row `11×9, FF, FF, 11`; order `01 c2 20 45` (Run, dest
  packed `0x0220,0xC045` — range-step `07EB` result, not raw target
  `0x0224,0xC046`); path 7×(1,1) (MP-limited; target delta 11,11).
- slot 1: target row `11×3, FF×8, 11`; order `01 c2 1e 49` (dest
  `0x021E,0xC049`); path 3×(1,1).
- enemy 17/20/22: target row stage0=`01`; orders `00 c2 2a 4c`, `00 c2 2b 4c`,
  `00 c2 2c 4c` (Walk, dest cursor+6,6 = `0x022A/2B/2C,0xC04C` — the infantry
  ±6 branch); paths 2,4,4×(1,1).
- Story verification (captured after round 1; crit/ammo-gate bytes): slot 0
  crit `+0x33..0x55` weapon-band bytes (`0x10..0x20`) = 9 values
  `11,10,10,12,11,10,10,18,18`; ammo gate `story+0x27+9 == 0` blocks stage 9 →
  row stages 0..8 = target, stage 9/10 = FF, stage 11 = target. Slot 1 weapon
  bytes = `11,1f,20` (3) → stages 0..2 = target, stage 11 = target.

**Round execution (clean pre/post tables in fixture):**
- Round 1: slot 0 moved to `0x021C,0xC041` (all 7 pairs), slot 1 to
  `0x0218,0xC043` (all 3), enemy 17 died, enemies 20/22 moved to
  `0x0229/0x022A,0xC04A`; RNG `04 03 02 → 40 18 12`. Menu re-entry state
  already shows post-return refresh (row 0 retargeted to slot 20, path 3 pairs).
- Round 2 at executor entry (RNG `40 18 12`): slot 0 target row `14`(20)×9,
  FF,FF,`14`, order `01 c2 23 48`, path 3×(1,1); slot 1 row `14×3, FF×8, 14`,
  order `01 c2 23 4e`, path 1×(1,1); infantry rows target stage0 `00`, orders
  `00 c2 2f 50` / `00 c2 30 50`, paths 4×(1,1) each.
- Round 2 at return `0x11B8:0x088E` (clean executor output, before post-return
  code): slot 0 → `0x021F,0xC044`, slot 1 → `0x0219,0xC044`, enemy 20 dead
  (x/y cleared to FFFF), enemy 22 → `0x022E,0xC04E`; RNG `40 18 12 → ba 02 40`;
  kill cleanup cleared target cells equal to dead slot 20 (rows 0/1 → FF).
  The fixture carries the full pre/post hex tables and trace.

**Follow-up capture (v3, local `/mnt/data/opencode/live-capture3/`):** GAME5 battle with
`2 Mechs and 6 humans` (party slots 0/1; enemy mechs 12/13; infantry 16,19-23). Per-03AB-call
map snapshots (`ptr_table`, `09ED`, full segment `0x1DE9` 0x3000 B) were captured at function
entry; `09ED` values varied by active unit/phase (`0x64` pre-plan slot0, `0xAC` slot1,
`0x32/0x4E/0x36/0x37/0x38` enemy calls, `0x39` at 1AE8 entry, `0x7B` after round). C replay
with per-call snapshots reproduced **all 10 target rows**, **9/10 orders** (slot1 differs:
LoS blocked at the entry snapshot because `1BFE`'s `1314/1DF8` calls update the viewport/map
before reading tiles), and **6/10 paths** (diffs trace to the same map-update timing and
`2474` mapping). Capture the map at `1631:1C49` (after `1314/1DF8`) and at `193B` entry to
close the remaining LoS/path parity.

**Capture v2 — tracked `fixtures/runtime/ai_round_game5_v2.json` (2026-12-18):** GAME5
battle vs `Attacking force: 4 humans` (party mechs 0/1 at `0x0215,0xC033`/`0x0215,0xC039`;
enemy humans 16/18/19/23 at `0x021F/0x0220/0x0221/0x0222,0xC041`). Encounter trigger forced
with `0x2A0F:D330=0` at the map (mask only; force generated by `0DAB:0D3D`); RNG at plan and
round start `69 0d 0b`; planning consumes no RNG. Live addresses matched previous run
(`03AB` `0xFE8B`, `1BFE` `0x116DE`, `1C49` `0x11729`, `193B` `0x134BB`, `1AE8:000C`
`0x1465C`, exec return `0x1240E`). Precision breakpoints: `03AB` entry, `1631:1C49` inside
1BFE after `1314/1DF8` (snapshot map segment + cursor + RNG + actor/target), `193B` entry,
`1AE8:000C` entry and return; Computer command calls `03AB` twice per party unit (first
`0x16CE`, then `0x1572` "computer currently moving"), Begin fight re-calls `03AB` for slots
`0,1,16,18,19,23` (`ret 0x07CB`), enemies auto at `ret 0x14B2`.
- **Map base finding (`207F:1DF8`):** `[09ED]` is recomputed inside every 1BFE from global
  cursor `[A44B/A44D]` low bytes: `xt=((x&0xFF)>>1&7)+2`, `yt=((y&0xFF)>>1&7)+2`,
  `base=xt+24*yt`. Actor-centered (`0800:17BB`) bases observed for plan calls
  slot0/1/16/18/19/23 = `0x4c,0x94,0x39,0x32,0x32,0x33`; round LoS events 1C49 bases
  `0x65,0xad,0x4b`. `1314`'s `7A4..7AC` writes are the 9 returned block codes; its
  `13D9` calls also rebuild props at `7AD..9EC`. **v25 resolution of slot16 path:** live
  `193B` entry snapshot at slot16 (`ev024`) had cursor block `(1,4)` so `1314/13D9` rebuilt
  a different property window (494 bytes vs base/ev034 block `(1,3)`); at cost index `0xAF`
  prop `0x2D & 0x09` makes step 2 cost 2 -> MP 3 allows 2 pairs. C's static base-map props
  had cost 1 -> 3 pairs. Ported `battle_map_13d9`/`battle_map_rebuild_1314` matches live
  `ev024`/`ev034` snapshots exactly; path slot16 now 2×(1,1).
- **Plan C replay (from base files):** all 6 plan calls match live **orders, target rows,
  facing, flags, map base, and paths (576/576)**. Duplicate Computer UI calls (events 0-15)
  are not needed for the final Begin-fight state.
- **Round C replay (`battle_run_round_exec`):** `1AE8:000C` pre state (RNG `690d0b`) ->
  post state matches live on **x/y/status/orders/target/paths/flags/RNG (`788596`)/unitrec/
  party story armor**; 2 shots fired: slot1 Path A medium laser kills infantry slot16
  (record8 byte0 -> FF, hp/armor 0), slot23 Rifle bit7 silent exit consumes its draws;
  slot18/19 range bands (VibroBlade/Pistol) skip before LoS; slot0 fails LoS/band. `Path A`
  kill cleanup side effects verified: `393C=1`, `409A=0x7E`, `D55E=0`, target table cells
  cleared, x/y `FFFF`, `0x14A=0` if record idx<2. Only residual round diff is **facing**
  (`3920` updated from `396C` via `0800:1732` animation script stream on accepted move;
  all moved units become 3; C leaves base facing). **v26 resolution:** `0800:1732` stream
  scripts were captured (table `0x3858:0x25A` 16 far pointers -> `0x2965:0x270+8*i`, 128
  bytes; static EXE file `0x2B4F0`; dir table `0x3858:2ED1` file `0x3D07C` 11 bytes). Ops:
  `FD <val>` stores `396C[slot]=val` (C `weapon_map[]`), `FE <N>` rewinds pointer by N
  (`0xFF` backs up one; `0x80..0xFC` skipped), non-negative byte returned to `409A`. 1AE8
  accepted nonzero step computes `dir=table2ED1[dy*4+dx]`; if `396C!=dir` selects stream
  `dir` (mech slots 0-3/12-15) or `dir+8` (infantry 4-11/16-23) and loads pointer; calls
  1732, stores AL to `409A`, copies `396C` to `3920[slot]`. C ported (`battle_anim_1732`,
  `battle_step_direction`, per-unit `anim_ptr`); live round now matches **facing 3920 and
  396C/weapon_map** (2 moves slot0: frames 5 then 6). Post-round `[09ED]=0xc8` changes
  outside 1DF8 model (presentation/refresh), not compared.

##### §3.11 Manual player plan C API (implemented 2026-12-18; v20 selftest)

Implemented in `btech-c/src/{battle.h,battle.c}` from the verified
`183B:1C1F` / `1543:0004` / `1543:07CB` writers (docs manual writers above):
- **State:** `BattleState.order_clear_flag[12]` = `[55E6]:3994` per-slot flags
  (183B:000A clears only 8; C memset makes 8–11 0); `picker_cursor` =
  `[55CA]:2B20` init `0x0C` (range `0x0C..0x17`); `plan_source` tag
  (`SCRIPTED/AI/MANUAL`; executor core does not branch on it).
- **`battle_manual_move_prepare(b,slot)`** (1C1F head): if `slot<0xC` and
  `order_clear_flag[slot]!=0`, clear the 48-byte `32C6` row to FF, clear the
  flag, sync `move_mode=FF`; slot≥0xC no-op. Presentation `1774` omitted.
- **`battle_manual_move_check(b,slot,sel)`**: `2`=BYPASS if `slot>=4`; `1`=EXIT
  if entry0 word `0xFFFF`, or `sel==2 && jump_mp==0` (C756 gate), or entry0
  byte0==sel; else `0`=PROCEED.
- **`battle_manual_order_insert(b,slot,sel,x,y)`**: duplicate scan compares
  bytes `+1..+3` only (match → `0`, existing duplicate kept); first FF entry
  gets `{sel, ((y>>12)&0xF)<<4|((x>>8)&0xF), x&0x7F, y&0x7F}` and
  `move_mode=sel` sync (return `1`); full row returns `-1` (original would
  write next row at +0x30; C guards).
- **`battle_manual_attack_prepare(b,slot)`**: slot<0xC clears flag only (no row
  clear). **`battle_manual_attack_list`** collects crit `crit_slots[0..34]` raw
  bytes where `raw&0x7F` in `0x10..0x20`, max 12.
- **`battle_manual_attack_heat_cap(b,slot)`**: mech slot && `heat==0x1E` (==,
  not >=) → OR 0x80 into all 12 target cells, return 1.
- **`battle_manual_attack_stage(b,slot,stage,raw)`**: raw bit7 → cell FF (0);
  FF cell → 0; dead target (`cell&0x7F`) → cell FF (0); live → `cell&0x7F` (1).
  **`battle_manual_attack_can_fire`**: `ammo_stage[stage]!=0`.
- **`battle_picker_step(b,slot,stage,choice)`**: cursor normalized 0x0C..0x17;
  dead cursor target auto-advances (C bounds to 12; original loop unbounded);
  choice 0 writes cursor to `target_table[slot][stage]` (0), choice 2 writes FF
  (0), choice 1 advances/wraps `0x17→0x0C` (1).
- **`battle_run_round_manual(b,rng,weapons)`**: `round_begin` + `battle_build_path`
  for slots with non-FF order entry0 + shared 12-pass executor core (no
  `battle_ai_plan_all`); `battle_run_round_ai` uses the same core. `v20` selftest
  covers F1–F16 and manual move/fire/order-consume/ammo-decrement round.
- **Open:** ~~3994 setter~~ resolved (03AB:0426 sets `3994[slot]=1` for party slots;
  C sets it in `battle_ai_plan_unit_ex`); C756 offset verified story `+0x32` (Jump MP
  identity still indirect); row-full reachability (original writes `+0x30` into next row);
  picker all-dead loop bound (original unbounded, C bounds 12 as deliberate safety);
  `0F24` range/nudge parity, `move_mode` resync C-only, manual presentation redraw.

##### §3.12 Ring 5d-b destination/map/LoS/path C port (implemented 2026-12-18; v21–v23)

- **Map/state model:** `BattleTileMap {props[0x800],len,base,gate}` (props = `[5588]:7AD`
  window, base = `[5586]:09ED`, gate = `[558A]:0150`, blocked iff `prop >= gate`);
  `cursor_x/y` (A44B/A44D), `facing[0x80]` (3920), `anim_timer/parity` (315A/315C),
  `step_cursor_x/y` (E486/E488), `step_dx/dy` (458E/4590), `step_blocked` (0D57E), `move_mp`
  (3770), `room_active` (E48E), `d331/d333`, `flag_3992/374c`, `weapon_map[24]` (396C);
  `battle_init` open-map default (all props 0, gate 1).
- **`battle_dir8` (207F:0971)** exact packed-delta comparator + 16-byte table
  `ff 06 02 ff 04 05 03 ff 00 07 01 ff ff ff ff ff` pinned as anchor
  `TABLE_0971_DIR16` (file `0x1FD00`; live `0x1DE9:0x0240`).
- **`battle_los_1bfe`** (v21, updated v24): calls `battle_map_update_base` (207F:1DF8
  `[09ED]=xt+24*yt` from cursor low bytes) before the E48E dummy target 0xD early-out; start
  idx `base+0x96`(+1 odd cursorX, xpar=0); parity/rowstep/carry ray march; blocked snaps to
  target; no iteration cap.
- **`battle_step_0006`** (v22): anim countdown/parity; 0971 from E486/E488 to target; turn lerp;
  k=7..0 cumulative 310A ring; candidate E486/E488 + 311A/312A + carries; trace index from
  bp+0C/0E; parity using A44B/A44D; mech idx±1 recheck; 16AB temp cursor when slot<0x80;
  commit E486/E488, facing, 458E/4590; failure zeroes 458E/4590 only.
- **`battle_move_blocker_16ab`** exact mech/infantry paths and flag attack branch (see §3.8);
  `battle_build_path` exact 193B order scan/facing/cost/masks/MP; executor movement uses
  `0800:191B` packed step + 16AB(flag=1).
- **03AB full producer in `battle_ai_plan_unit` (v23, order fixed v24):** target scan with
  class ranges + one wrap, E48E/d333/d331 exclusions, packed 0BB5; range score computed first
  (mech raw crit bytes indexing `combat_weapons[raw].b3 & 0xE0` min>>3; infantry equipped
  weapon `(b3>>5)&7` from C5DB/C597 = unitrec record+0x0B window); **1BFE called
  unconditionally before the ±6 branch** (updates map.base via 1DF8); ±6 branch for
  infantry→mech (far-side cursor±6 with carry masks 0xF7F/0xF07F/+0x80/+0xF80, flags
  3992/374C) then resets score/LoS; branch score==0 / LoS blocked → direct 07A3, else 07EB
  `dist-score` steps with sx/sy carry fixes; 097C melee check (party mech target<0x10 / enemy
  mech target<4, LoS clear, |unpackX|<=3, |unpackY|<2 → order byte0 FF, facing actor→target,
  weapon_map FF); signed heat cap; mech stages 0..9 via 10A2 + stage 11; infantry stage0
  (+D333/D331 FF overwrite); tail calls 193B. `battle_ai_select_target` wraps to enemy
  infantry for party mechs / party mechs for enemy infantry (C bounds 2 phases; no-target
  returns -1 from the helper, while `battle_ai_plan_unit` applies the v28 slot-0x17 edge).
- **`battle_range_band`** packed 0BB5 + 0F24 mech sub-tile nudge; **`battle_distance_octile`**
  now unpacks both packed words (`0BB5`).
- **Weapon table:** live `[5652]:0x2ED8` 33×0x11 records captured; C `combat_weapons` regenerated
  from live bytes (names Cudgel..Kick; index 0x20 Kick dmg 10). Range score indexes raw
  equipment byte 0x10..0x20; 10A2 uses raw-1.
- **Executor/round corrections (v24 + live capture v2):**
  - `battle_run_round_exec(b,rng,weapons)` public API: `battle_round_begin` + shared 12-pass
    executor core on the **prebuilt** plan/path rows (no 03AB/193B rebuild); `battle_run_round_ai`
    and `_manual` still plan/build as before.
  - Executor attack loop now calls `battle_los_1bfe` with cursor snapped to attacker coords
    before ammo decrement/fire (`1AE8:011F-01C1`); blocked LoS skips stage without consuming
    ammo/RNG/marking the cell.
  - Path A kill cleanup (1AE8:1B15) implemented in `battle_apply_infantry_damage`: record byte0
    `0xFF`, hp/armor zeroed (existing), `marker_393c=1`, `display_409a=0x7E`, `d55e=0`, target
    table cells equal target -> FF, x/y `0xFFFF`, `combat_active=0` if record idx<2.
  - `battle_init` initializes all unit x/y to `0xFFFF` (183B:000A clears positions); active
    units override via setup/add.
  - Enemy infantry equipped weapon mapped from unitrec window (`C597`: record slot-8 byte
    +0x0B), verified live: slot16/18/19/23 = 07/03/07/08 (Pistol/VibroBlade/Pistol/Rifle).
  - **Dynamic map window (v25):** `BattleTileMap` now carries optional `raw[0x3000]` +
    `raw_len` full `1DE9` map segment. `battle_map_rebuild_1314` (called in `battle_los_1bfe`
    before `battle_map_update_base`/E48E) implements `207F:1314` + `13D9`: block coords
    `((A44B&FF)>>4, (A44D&FF)>>4)` ±1 3×3 blocks, 8×8 output blocks stride 0x18, branch
    transforms (grid codes negative direct copy / 0x70 from 209D / template patterns via
    211D/213D/20DD), return code `grid1|grid2` at `7A4..7AC`; copies `raw[7AD..FAD]` to
    `props`. Live snapshot check: 0 props/scratch/neigh diffs for ev024 & ev034. v25 selftest.
  - **Facing animation stream (v26):** `battle_facing_streams[16][8]` (static EXE file
    `0x2B4F0`; anchor `FACING_STREAMS_16x8`), `battle_step_direction` (table 0x2ED1; anchor
    `TABLE_2ED1_STEPDIR`), `battle_anim_1732` and per-unit `anim_ptr`/`weapon_map` (=396C)
    /`display_409a`; executor accepted-move block now performs the 1AE8:113C-1191 dir compare,
    stream pointer load (dir or dir+8), 1732 call, 409A store and `3920=facing` copy. v26
    selftest.
  - Live fixture gate: `python3 tools/playtest/ai_diff.py` replays
    `fixtures/runtime/ai_round_game5_v2.json` (full 1DE9 map segment in fixture; plan 576/576
    paths + round 3920/396C + negative control; **0 known-open notes**).
- **Open (updated 2026-12-19 v36):** post-round `[09ED]` change; 16AB presentation;
  exotic no-target wrap extension (`bp-2 == 0xFFFF` when no candidate found; original
  unbounded re-wrap past 0x17, C guards to 2 phases); 193B beyond-array guard (C guard
  behaviorally equivalent for reachable states: `[55D8]:0x40B4` path array ends at `0x42F4`,
  immediately followed by `[567E]:0x42F6` visibility; only slot 23 abuts and its 14th pair is
  unreachable with MP flat 6); 0C63 enemy-group quirk (trailing C614 cleanup now ported);
  manual redraw.

### 4. TARGETING / LINE OF SIGHT & RANGE CHECK

**Function:** `ghidra_guess_1000_0934_10934`
**File:** `GeneratedCode10.cs` (lines 3466-3832)
**Segment:Offset:** 1000:0934 (linear 0x10934)

**Parameters (stack):**
| Param | Stack Offset | Description |
|-------|-------------|-------------|
| Unit ID | `[BP+0x6]` | Slot index 0-23 |
| Param   | `[BP+0x8]` | Weapon/attack type selector |

**Data access pattern:**
- Segment pointers loaded from DS:0x5582, 0x5584, 0x5590, 0x5592
- Unit X: `ES:[SI + 0x4004]` (SI = UnitID << 1)
- Unit Y: `ES:[SI + 0x4036]`
- Cursor X: `ES:[0xA44B]`
- Cursor Y: `ES:[0xA44D]`
- Weapon data accessed via: `BX = 0x11 * param` (weapon struct stride = 17 bytes, base `0x2ED8`)
  - `DS:[BX + 0x2EE4]` = flags byte: bit 7 = personal weapon, bits 6-0 = cluster column (record +0x0C)
  - `DS:[BX + 0x2EE6]` = range bands (record +0x0E): bits 7-5 = short, bits 4-0 = medium
  - `DS:[BX + 0x2EE7]` = long range byte (record +0x0F)

**Logic:**
1. Classifies Unit ID range (0-3, 4-11, 12-23) → different team assignments
2. Fetches unit's current X/Y from position arrays
3. Compares with cursor/target position
4. Adjusts internal target coordinates iteratively
5. Coordinate masking with `0xF7F` and `0xF07F` → sub-pixel grid granularity
6. **Range-band classification** (this function's real job; it is *not* the LoS check — that is
   `ghidra_guess_1000_160E_1160E`, §5):
   - Distance from the unit to the targeting cursor is computed by `ghidra_guess_1000_05C5_105C5`
     (called at `1000:0976`/`1000:09DF`) with the packed coords of unit vs cursor.
   - The weapon's three range bands come from the definition record (`BX = 0x11 * [BP+0x8]`):
     - **short** = `(+0x0E >> 5) * 3`, **medium** = `(+0x0E & 0x1F) * 3`, **long** = `+0x0F`
     - the `×3` is applied to short/medium unless `+0x0C` has bit 7 set or the weapon is Kick (`0x20`)
   - Classification (verified against `1000:0934`): `dist < short → 0`, `< medium → 1`,
     `< long → 2`, else → `3`.

**Return value (AX) — range band:**
- `0` = short range
- `1` = medium range
- `2` = long range
- `3` = out of range (caller skips the unit; `AX < 3` means it can act)

---

### 5. LINE OF SIGHT / FIRE VALIDATION

**Function:** `ghidra_guess_1000_160E_1160E` (Reko name `fn1631_1BFE`)
**File:** `GeneratedCode11.cs` (lines 1570-2059)
**Segment:Offset:** 1000:160E (linear 0x1160E)

Called from the combat loop at `GeneratedCode13.cs:2184` with 4 stack params:
| Param | Stack Offset | Source |
|-------|-------------|--------|
| `attacker_id` | `[BP+0x6]` | Current unit slot ID (unused in function body) |
| `target_id` | `[BP+0x8]` | Target unit slot ID |
| `target_x` | `[BP+0xA]` | Target's X coordinate |
| `target_y` | `[BP+0xC]` | Target's Y coordinate |

Attacker position is read from global cursor at `seg5582->A44B` (X) and `seg5584->A44D` (Y).

**Returns:** `AX` = 0 (blocked, cannot fire) or non-zero (LoS clear, can fire).

#### 5.1 Algorithm (Ray-Cast LoS)

```
fn_can_fire(attacker_id, target_id, target_x, target_y):
    cur_x = cursor.A44B    // attacker X from global cursor
    cur_y = cursor.A44D    // attacker Y
    
    // Special case: training dummy
    if (seg559C->E48E != 0 && target_id == 0xD):
        return 1           // training dummy always targetable
    
    // Initialize map tile index
    map_index = seg5586->ptr09ED + 0x96  // base map tile data + 150 offset
    diagonal_parity = 1
    y_subpixel = cur_y & 1
    if (cur_x & 1):                       // odd X → adjust start
        map_index++
        diagonal_parity = 0
    
    // Calculate initial 8-direction angle (ghidra_guess_0000_2F6F_02F6F)
    direction = fn_direction(cur_x, cur_y, target_x, target_y)
    
    can_fire = 1
    
    // FIRST TILE CHECK at starting position
    tile_prop = seg5588->data[map_index + 0x7AD]
    if (seg558A->skill_gate_0150 <= tile_prop):
        return 0  // blocked at starting position
    
    // MAIN RAY-CAST LOOP
    while (cur_x != target_x || cur_y != target_y):
        // Recalculate direction to home in on target
        new_dir = fn_direction(cur_x, cur_y, target_x, target_y)
        dir_diff = (new_dir - direction) & 7
        if (dir_diff != 0):
            if (dir_diff < 5): direction++   // rotate clockwise toward target
            else:              direction--   // rotate CCW (wrap around)
            direction &= 7
        
        // Step one unit in current direction
        cur_x += a328A[direction]  // X delta for this direction
        if (cur_x & 0x80):         // sub-pixel carry/underflow
            cur_x += a32AA[direction]
        
        cur_y += a329A[direction]  // Y delta
        if (cur_y & 0x80):         // sub-pixel carry/underflow
            cur_y += a32BA[direction]
        
        // Diagonal stepping (Bresenham-style tile index advance)
        if (a328A[direction] != 0):
            diagonal_parity = (diagonal_parity + a328A[direction]) & 1
            if (diagonal_parity == 0):
                map_index += a328A[direction]
        
        if (a329A[direction] != 0):
            y_subpixel = (y_subpixel + a329A[direction]) & 1
            if (y_subpixel == 0):
                map_index += a32CA[direction]  // extra Y diagonal advance
        
        // CHECK TILE BLOCKING at new stepped position
        tile_prop = seg5588->data[map_index + 0x7AD]
        if (seg558A->skill_gate_0150 <= tile_prop):
            // BLOCKED: snap to target, mark blocked
            cur_x = target_x
            cur_y = target_y
            can_fire = 0
    
    return can_fire
```

#### 5.2 Direction Tables (8-entry word arrays in DS segment)

| Address | Reko Name | Content | Purpose |
|---------|-----------|---------|---------|
| `DS:a328A` (0x328A) | `a328A[]` | 8 × `word16` | X-coordinate delta per direction |
| `DS:a329A` (0x329A) | `a329A[]` | 8 × `word16` | Y-coordinate delta per direction |
| `DS:a32AA` (0x32AA) | `a32AA[]` | 8 × `word16` | X sub-pixel carry correction |
| `DS:a32BA` (0x32BA) | `a32BA[]` | 8 × `word16` | Y sub-pixel carry correction |
| `DS:a32CA` (0x32CA) | `a32CA[]` | 8 × `int16` | Extra map index advance for Y diagonal |

The "sub-pixel corrections" handle carry/underflow in the coordinate system: `(byte)val & 0x80` detects crossing a 256-unit boundary.

#### 5.3 Skill Gate (Tile Blocking Check)

Two identical checks occur — at origin and each step:
```
tile_property = seg5588->data[map_index + 0x7AD]   // per-tile blocking strength
skill_gate = seg558A->t0150                          // global threshold

if (skill_gate <= tile_property) → BLOCKED
if (skill_gate > tile_property)  → PASSABLE
```

#### 5.4 Segment Pointers for LoS

| DS Offset | Seg Field | Memory | Purpose |
|-----------|-----------|--------|---------|
| `DS:0x5582` | `ptr5582` | `->A44B` | Cursor/attacker X |
| `DS:0x5584` | `ptr5584` | `->A44D` | Cursor/attacker Y |
| `DS:0x5586` | `ptr5586` | `->09ED` | Map tile data base pointer |
| `DS:0x5588` | `ptr5588` | `->[index+0x7AD]` | Tile blocking property (b07AD) |
| `DS:0x558A` | `ptr558A` | `->0150` | Skill gate threshold (t0150) |
| `DS:0x559C` | `ptr559C` | `->E48E` | Combat-in-progress flag |

---

### 6. TO-HIT FORMULA (2D6 SYSTEM)

The game implements a **tabletop BattleTech 2D6 to-hit system** — confirmed via Spice86 reverse engineering.

#### 6.1 2D6 Roll Generator

**Function:** `ghidra_guess_0000_30DD_030DD` (linear `0x30DD`). Generates a **2–12** roll matching
tabletop 2D6: `d6()` = rejection-sample `RNG() & 0x7` until `≤ 5`, then `+1` → 1–6; `roll_2d6()` =
`d6() + d6()`. Called once per attack for the to-hit roll (`1465:0A42`). The underlying rotate-through-carry byte roller is specified in
**§16** (canonical RNG spec).

#### 6.2 To-Hit Target Number (TN)

The target number is computed in the combat loop at `[BP-0x30]` (GeneratedCode13.cs lines 2444-2886).

**Base TN** (line 2444-2455):
```
[BP-0x30] = action_code * 2 + 4
```
Where `action_code` is the return from `ghidra_guess_1000_0934_10934` (targeting state check):
| Action Code | Range Band | Base TN |
|-------------|------------|---------|
| 0 | No target / out of range | 4 (minimum) |
| 1 | Short range | 6 |
| 2 | Medium range | 8 |
| 3 | Long range | 10 |

**Special override** (line 2457-2466): If weapon type = 0x20 (kick/unarmed), override TN = 3.

**Skill subtraction** (verified 2026-12-18 from `1AE8:071B-0747`, live full-loop
capture): the TN setup subtracts the shooter's **pilot skill byte** for the weapon's skill
class from the `0x11`-byte unit/pilot record array at `ES:[0x5648]:C614`:
```
skill_class = weapon_record[0x10]           // 0 blades,1 pistol,2 rifle,3 gunnery,4 kick
record_idx  = party mechs 0-3: story slot +0x79 (owned-unit slot)
              enemy mechs 12-15: story slot (slot-8) +0x79
              party infantry 4-11: slot-4
              enemy infantry 16-23: slot-8
TN -= unit_record[record_idx].byte[4 + skill_class]   // unsigned byte, sub [bp-30],ax
```
The older "popcount(~story 0x24) + popcount(~story 0x25)" reading describes the kick
actuator popcount helper (`1B44`, used by stage-0xB kick TN), not this per-weapon pilot
skill subtraction. C `battle_fire_shot_core` now subtracts this byte for live shots; the
raw live full-loop capture confirmed TN matched after the fix (round 1/2 RNG exact).

**Attacker movement modifier** (lines 2540-2551; corrected 2026-12-17):
```
order_mode = ES:[BX + 0x32C6]     // byte0 of order entry 0 for the attacker slot
TN += sign_extend(order_mode) + 1
```
`0x32C6 + slot*0x30` is the per-slot 48-byte **order queue** (24 slots; row stride 0x30,
12 entries ×4 bytes `{mode, packed target coords}`, all-0xFF init). Entry0 byte0 is the
movement mode: `0xFF` = no move/stationary → `sign_extend(0xFF)+1 = 0`; `0x00` = Walk → +1;
`0x01` = Run → +2; `0x02` = Jump → +3. Player move orders are written by
`183B:1C1F(slot, selection)` (selection 0/1/2 = Walk/Run/Jump; Jump requires `C756 != 0`);
AI `1631:03AB` writes `1` (Run) when a mech's heat byte is 0 else `0` (Walk), and the
same routine fills the attacker's target table plan. `3506` is simply row 12 base
(`32C6 + 12*0x30`, enemy mech slots 12–15); `32DE`/`351E` are byte +0x18 of those rows.
`183B:193B` scans 4-byte entries (mode + packed coords) to build the path-step rows;
`1AE8:0F08` matches target coords and shifts the queue left as orders are consumed. The old
"terrain TN modifier" reading was wrong: the write sites are order-generation functions
(`1631:03AB`, `183B:1C1F`), not a terrain table.

**Target movement modifier** (lines 2568-2575; corrected 2026-12-17):
```
TN += sign_extend(ES:[BX + 0x2D1A])  // ES=[0x5656]; BX = target's accepted-step count
```
Indexed by the target's per-slot movement count (`[bp-78h]` array, 0..12); the 13-byte table
is `00 00 00 01 01 02 02 03 03 03 04 04 04` (0–2 steps 0, 3–4 +1, 5–6 +2, 7–9 +3, 10–12 +4)
— the classic target-movement modifier, not terrain. Terrain/LoS blocking remains the
separate `DS:[0x5588]→[index+0x7AD]` property check against the `t0150` gate.

**Story state penalty** (lines 2655-2665):
```
if (unit.story_state @ 0xC79B != 0)   // citadel attacked or destroyed
    TN += 2
```

**Heat penalty** — Player units (unit_id < 4, lines 2705-2749):
```
status_byte = ES:[BX + 0x6E]   // unit heat level
if (status_byte >= 8)  TN += 1    // threshold 1: heat ≥ 8
if (status_byte >= 13) TN += 1    // threshold 2: heat ≥ 13 (total +2)
if (status_byte >= 17) TN += 1    // threshold 3: heat ≥ 17 (total +3)
if (status_byte >= 24) TN += 1    // threshold 4: heat ≥ 24 (total +4)
```

**Heat penalty** — enemy mechs (slots 12-15, lines 2842-2886):
```
status_byte = ES:[BX + 0x66]   // enemy-mech heat penalty (different offset)
if (status_byte >= 8)  TN += 1
if (status_byte >= 13) TN += 1
if (status_byte >= 17) TN += 1
if (status_byte >= 24) TN += 1
```

**Scope:** the story (+2) and heat-ladder addends apply only to party mechs (slots 0-3) and
enemy mechs (slots 12-15); infantry slots 4-11 and 16-23 get base + skill + the two movement modifiers only (no heat/story terms).
The heat compares are signed 8-bit (`jl`, thresholds 8 / `0x0D` / `0x11` / `0x18`).

**Target terrain/cover modifier (TN addend; legacy name "heat scratch")** — the target's
`[0x32AE]` (`BattleUnit.heat_vis`, legacy misnomer) signed byte is arithmetic-shifted and added
to the shooter's TN: `>>3` for mech targets (0-3/12-15), `>>1` for non-mech targets
(4-11/16-23) — `1465:0924/0771`; implemented in `battle_fire_shot`/`battle_fire_shot_exec`.
`[0x32AE]` is **not heat**: `0800:0E4B` derives it from the target cell's raw map tile property
`[0x3750]` plus cursor parity (infantry 0/2/4; mechs 0/8/0x10) when `[D346]==0`, `prop<0xF6`,
`(prop & mask)!=0`, `(prop & 0xF0)<0x30`; dead/offscreen slots retain stale values. See §24.2
and the live4 audit (2026-12-18).

#### 6.3 Heat Generation per Shot

After to-hit TN calculation but before the hit check, weapon heat is accumulated (GeneratedCode13.cs lines 2670-2697):

```
// Only mech slots generate heat: party 0-3 (pool 0x92) and enemy 12-15 (pool 0x8A).
// Slots 4-11 (player infantry) and 16-23 (enemy infantry) generate NO heat.
SI = 0x11 * weapon_slot              // weapon definition stride
ES = DS:[0x5652]                      // (= data segment; same table as DS:0x2ED8)
AL = ES:[SI + 0x2EE5] & 0x0F          // heat per shot = low nibble of record +0x0D
pool[slot] += AL                      // every shot (hit or miss), before hitloc/cluster/to-hit
```

The definition record at `DS:0x2ED8` (stride 0x11) stores the stats below — there is **no separate
"instance" table**; `[0x5652]` is the data segment and `0x2EE4` = record `+0x0C`:
| Record Off | Abs | Field |
|-----------|-----|-------|
| `+0x0C` | 0x2EE4 | bit 7 = personal/infantry weapon; bits 6-0 = cluster column (1 = single-shot) |
| `+0x0D` | 0x2EE5 | low nibble (`& 0x0F`) = heat per shot; high nibble = minimum range |

The heat pool offset differs between player (`0x92`) and enemy (`0x8A`) units, at segment `DS:[0x5658]`.

#### 6.4 Heat Dissipation (End-of-Round Reset)

**Canonical: §24.2.** The end-of-round dissipation runs once per round for party mechs
(0-3) and enemy mechs (12-15) via story slots 0-3/4-7: pool is added to the penalty through the
full `wLoc06` formula, pool cleared, surge `+6`/counter--, relief `-4` when
`(s8)32AE != 0 && 3750 < 0x10` (legacy C field names `heat_vis`/`heat_range`), lower clamp 0,
upper clamp `0x1E` (with the original group-index quirk). The earlier description here — `1000:0673`, "enemy pool/penalty never
cleared", and the "-4 weapon-range check" wording — was superseded by the verified `0FAE:0C63`
decode (2026-12-17).

#### 6.5 Ammo Check (lines 4610-4670)

**Corrected 2026-09-29 (WIP C5):** this is *not* an ammo check. `+0x0C` (abs `0x2EE4`) is the
weapon **class/cluster byte**, not a shots count — there is no per-weapon ammo field in the
definition table at all.

```
ES = DS:[0x5652]                    // data segment
SI = 0x11 * weapon_slot

TEST ES:[SI + 0x2EE4], 0x80         // bit 7 = personal/infantry weapon
if NZ:  goto skip_cluster           // personal weapons: no cluster table

CMP ES:[SI + 0x2EE4], 0x1          // cluster column ≤ 1 ? (energy, SR Missile, Inferno, Kick)
if ≤ 1 (JBE):
    → single-shot path (damage = +0x0B, no cluster table)

else (column ≥ 2):
    → 2D6 + cluster hits table (LRM/SRM), total = hits × +0x0B
```

The class byte `ES:[SI + 0x2EE4]` (record `+0x0C`) is **read-only during combat** — the code only
tests bit 7 and compares the low bits.

**091D-path exit for bit-7 records (mapped 2026-12-14, live-verified):** the gate above is
`09F1–0A12`, and its bit-7 branch is `0A03: je 0A08 / 0A05: jmp 0CD3` — a record with bit 7 set
fired from a 091D-slot attacker (0–3/12–15) exits the per-shot loop **before** the to-hit roll:
sequence = hitloc `0971` (1×2D6, consumed) → `09F1` index → `09FD` test → `0CD3` wrap-up
(presentation `12C7`, no 1DAB message, no damage — verified: dr1's Rifle/Crossbow silent shots
consume exactly one 2D6 each with zero armor/message effects; dr2 live flag read:
rec `0x06/0x07/0x08/0x05` flag `0x81` exit, rec `0x0F/0x10/0x11/0x17` flag `0x01` continue,
rec `0x1E/0x1F` flags `0x03/0x05` → cluster). The middle path has **no** such exit: middle
flag-`0x80` shots run the `07BA` `19F3` loop (zero draws — no `0x36DB` refs, no far calls in
proc+callees) then confirm at `07D9` with print + direct damage. So "skip cluster table" means
*no cluster multiplication on a hit*, not *no to-hit*: 091D bit-7 shots never reach a to-hit.
Rebuild gap (for the Ring-5 brief): `battle.c` tests `flags >= 2` for cluster — must mask
(`flag & 0x7F` column; `flag & 0x80` → 091D visuals-only exit), else Rifle/Crossbow wrongly cluster.

Ammo is tracked entirely on the **mech's 125-byte per-unit struct** in segment `0x2A02`:

**Player units (0-3):**
```
DEC byte ptr [0x2A02 : 0xC74B + unit_id * 0x7D + stage_counter]
```
- Guard: `unit_id < 4 && stage_counter < 0xB` (stage_counter = [BP-0x42], 0..0xA)
- Guard: value != 0xFF (empty/absent ammo bin)
- Base 0xC74B = 0xC724 + 0x27: offset 0x27 = byte 39 = first CurrentAmmo[0] in the mech struct
- The stage_counter (0..0xA) indexes into ammo bins 0-10 matching the 10-slot CurrentAmmo[10] array

**Extended pool units (12-15):**
```
DEC byte ptr [0x2A02 : 0xC363 + unit_id * 0x7D + stage_counter]
```
- Same stride and guards, different base

**Player infantry (slots 4-11):** use a burst counter mechanism instead of ammo bins:
```
INC byte ptr [0x2A02 : 0xC5D4 + unit_id * 0x11 + skill_class]
```
- Per-(slot, skill class) counter capped at 4 (CMP 0x4, JGE = skip; cap consumer unlocated, §23.2)
- Tracking at `DS:[0x5648]→[BX+0xD358]` (consecutive count) and `[BX+0xD360]` (last-fired skill class)
- Infantry get unlimited "bursts" of up to 4 shots; enemy infantry (16-23) skip this block
- No ammo is decremented for any infantry slot (`1000:47B9`–`4817`, §23.4)

#### 6.6 Cluster Weapons — Damage Grouping (lines 4636-4693)

LRM and SRM weapons fire as a **single aggregated salvo** — per-missile hit location rolling is NOT implemented:

```
// Read per-missile damage and cluster column index
damage_per_missile = ES:[SI + 0x2EE3]       // record +0x0B (LRM=1, SRM=2 per missile)
cluster_col        = ES:[SI + 0x2EE4]        // record +0x0C; bit 7 = personal weapon, low 7 = column

if (bit 7 SET): → skip cluster table, direct damage (personal/infantry weapon)
if (cluster_col <= 1): → skip cluster table (single-shot: energy, SR Missile, Inferno, Kick)

// Cluster hits table lookup
Call 0000:30DD (2D6 roll)                  // 2D6 (2-12)
index    = 2D6 * 7 + cluster_col            // row*7 + column (row=2D6 result, col=low7 of 0x2EE4)
ES = UInt16[DS, 0x566C]                     // cluster table segment
hits     = UInt8[ES, (BX + 0x2E5E)]        // number of missiles that hit
total_damage = damage_per_missile * hits    // single aggregated value → [BP-0x7C]
```

Key points:
- **Cluster table** at `DS:[0x566C]→0x2E5E`: 7-byte stride per row; column index = weapon flag (low 7 bits of `0x2EE4`), 0–8 in practice (93-byte flat table, indices 0–92); 11 rows (2D6=2..12, min live index 7*2+2=16)
- **Result**: single total damage value → applied to ONE hit location (not per-missile distribution)
- **Ammo**: The definition table is read-only; `0x2EE4` is the class/cluster column, **not** a shots count. Actual ammo consumption happens on the mech struct ammo bins (see §6.5)
- **Energy weapons** (bit 7 set): skip cluster table entirely, using a different direct-damage path

#### 6.7 Hit Determination (lines 4696-4708)

```
Call 0000:30DD (2D6 to-hit roll)
if (roll < TN)  → MISS
if (roll >= TN) → HIT
```

**On MISS** (line 4709-4734):
- Display miss message (string at segment 0x3EDE)
- Set damage = 0
- Check if unit has returning fire capability
- **Miss tail gate** (`1465:0A64/0839`): target `32AE != 0` (C legacy field `heat_vis`) &&
  weapon index in `{0x0B,0x10,0x11,0x12}` && target `3750` (raw map tile property, C legacy
  field `heat_range`) in unsigned `0x10..0x3F` → consume one 2D6 (roll 5..9 no-op, else
  presentation/position call — open). Implemented as `battle_tail_armed`/`battle_fire_tail`.

**On HIT** (line 4953-4985):
- Display hit message (string at segment 0x3EE7)
- Call damage application with [BP-0x60] (hit location from the 2D6 x 11-wide table; the RNG & 0x8 to 0x2E43 read is the kick-only override, see 6.8)
- Set [BP-0x56] = 1 (hit flag)

#### 6.8 Hit Location Selection (lines 4586-4607, 4367-4450)

The hit location offset is determined by two complementary paths:

**Path A — kick-only override** (gated on `[BP-72] == 0x20`, lines 4590+): the
raw-`0BC0` byte is masked (`BX = AX & 0x8`, i.e. 0 or 8) and read through the
2-entry table at `ES:[BX + 0x2E43]` (`0x13`=LL / `0x18`=RL), overwriting the
`[BP-0x60]` computed below. Verified vs `1465:0990-09EE` (unicorn
tables_bench K-slice 24/24 + gate): this path never fires for non-kick
weapons — the general hit location always comes from Path B.

**Path B — hit-location row mapping (verified 2026-12-18 from `1AE8:091D-0990`):**
```
BX = [BP-0x28]  // TARGET combat slot (0..23)
ES = [0x563C] = game segment (0x2A0F)
link = ES:[BX + 0x396C]      // 396C[target_slot] (per-unit link byte)
if link == 0xFF:
    ES = [0x5666] = game segment
    link = ES:[BX + 0x45B6]  // 45B6[target_slot] fallback (last non-FF link)
dir = 207F:0971(actor_cursor_x, actor_cursor_y, target_x, target_y)
      // 011F-0158; FFFF → stored direction 0 (`[BP-0x60]`)
row = ES:[0x2D11 + (link - dir)]   // signed index; static bytes before 0x2D11
                                   // are valid rows for negative indices (-7..0)
hitloc = [0x2E40][row*11 + 2D6]    // 2D6 column used directly
```
`[BP-0x60]` before the hitloc assignment is the **direction** from 0971 (it is
overwritten by the hit-location code afterwards). The table at `0x2D11` therefore
must be indexed with signed `link - dir`, not with `link - 0x11`. C fixed this in
**v30**: `battle_hitloc_row_live()` implements the signed index + `45B6` fallback,
`battle_sync_link45b6()` copies `396C -> 45B6` after each shot (actor then target,
`1AE8:12C7`), and `battle_fire_shot_exec()` uses live row mode; legacy
`battle_fire_shot` keeps staged `link/link_base` for the corpus/selftests. Also fixed
in v30: pilot skill subtraction and weapon `+0x0D` heat byte (see §6.2).
The two-entry table at `0x2E43` holds LL/RL (`0x13`/`0x18`) and is only reached
through the kick gate; for every other weapon the hit location comes from the
2D6 × 11-wide row table. `[BP-0x60]` after this mapping indexes the 125-byte story
slot struct at `C724 + unit_id*125 + offset`.

---

### 7. COMPLETE COMBAT DAMAGE APPLICATION PIPELINE

**File:** `GeneratedCode13.cs` (segment 1000, function starting ~0x4C00)
**Key variables on stack frame:**

| BP Offset | Variable | Description |
|-----------|----------|-------------|
| `-0x0C` | unit_id | Target unit slot (combat index 0-23, mapped to story slot) |
| `-0x28` | combat_slot | Original combat loop iteration slot |
| `-0x30` | target_number | To-hit target number (TN, built earlier in phase) |
| `-0x34` | ammo_counter | Remaining shots counter for multi-shot/volley |
| `-0x48` | weapon_slot | Weapon mount/body part index (stage counter, 0-10) |
| `-0x52` | armor_value | Current armor value at the hit location (read from struct) |
| `-0x56` | hit_flag | Set to 1 if attack hit, 0 if miss |
| `-0x60` | loc_offset | Hit location offset within 125-byte mech struct |
| `-0x7C` | damage | Damage accumulator (per-missile damage × cluster hits) |

**Overall flow:**

```
Weapon Definition Loading (§7.1)
  │
  ├─► Non-cluster weapon (§7.2a): damage = per-missile damage
  └─► Cluster weapon (§7.2b): damage = per-missile × cluster_table[2D6*7 + col]
  │
  ▼
To-Hit Check (§7.3): 2D6 vs TN
  │
  ├─► MISS: damage = 0, display miss message
  │
  └─► HIT: display hit message
  │
  ▼
Hit Location Selection (§7.4): via RNG + 2-entry table at [0x566A]:0x2E43
  │
  ▼
Armor Read (§7.5): armor = story_struct[C724 + unit_id*125 + loc_offset]
  │
  ▼
CMP damage vs armor
  │
  ├─► damage <= armor (§7.6 Normal Path):
  │     story_struct.armor -= damage
  │     if loc in [0x1C-0x23]: call critical_handler(unit, loc)
  │     damage = 0
  │
  └─► damage > armor (§7.7 Overkill Path):
        excess = damage - armor
        story_struct.armor = 0
        if loc in [0x1C-0x23]: call critical_handler(unit, loc)
        damage = excess
  │
  ▼
Slot Advance (§7.11): loc_offset = advance(loc_offset)
  │
  ▼
  CMP damage, 0
  │
  ├─► damage > 0 → LOOP back to Armor Read (§7.5) with next location
  │
  └─► damage == 0 → DONE
```

---

#### 7.1 Weapon Definition Loading (lines 4586-4648)

Sets up weapon data and computes base damage per missile:

```
    // Hit location was already resolved upstream (1465:093F-098D): link byte,
    // row table [0x2D11], one 19DD roll used directly as the 2D6 column into
    // the 11-wide [0x2E40] rows -> [BP-0x60]. Then, ONLY if [BP-0x72]==0x20
    // (kick), a mod-5/link-quotient + raw-0BC0 draw + [0x2E43][RNG&8] override
    // replaces [BP-0x60] (1465:0990-09EE; verified by unicorn tables_bench).
    // Non-kick weapons never touch 0x2E43.

    // Weapon data access (definition record; base 0x2ED8)
    SI = [BP-0x48] * 0x11    // weapon_slot × 17-byte stride
    ES = UInt16[DS, 0x5652]   // = data segment (same table as DS:0x2ED8)

    // Personal-weapon check
    TEST ES:[SI + 0x2EE4], 0x80   // record +0x0C bit 7
    if NZ → skip cluster table (personal/infantry weapon)

    // Base per-missile damage
    AL = ES:[SI + 0x2EE3]      // record +0x0B (damage; LRM=1, SRM=2 per missile)
    AH = 0
    [BP-0x7C] = AX             // store as initial damage

    // Cluster weapon check
    CMP ES:[SI + 0x2EE4], 1    // record +0x0C (cluster column)
    JBE → skip cluster table (single-shot weapon)
```

**Weapon definition record** at `DS:0x2ED8` (stride 0x11 = 17 bytes) — see §21 for the full table:

| Offset | Abs | Field |
|--------|-----|-------|
| `+0x0B` | 0x2EE3 | damage (per-missile for cluster) |
| `+0x0C` | 0x2EE4 | bit 7 = personal/infantry weapon; bits 6-0 = cluster column (1 = single-shot) |
| `+0x0D` | 0x2EE5 | low nibble = heat per shot, high nibble = minimum range |
| `+0x0E` | 0x2EE6 | range bands: bits 7-5 = short, bits 4-0 = medium |
| `+0x0F` | 0x2EE7 | long range |
| `+0x10` | 0x2EE8 | skill class |

---

#### 7.2a Damage Value — Non-Cluster Weapons (lines 4636-4648)

For weapons with `0x2EE4 <= 1` (single-shot, non-cluster):
- Base damage = `ES:[SI + 0x2EE3]` (per-missile damage field)
- Stored directly to `[BP-0x7C]`

#### 7.2b Damage Value — Cluster Weapons (lines 4649-4693)

For weapons with `0x2EE4 > 1` (LRM, SRM, multi-shot):

```
    FarCall to 0000:30DD (2D6 roll)    → AX = 2..12
    CX = 7
    IMUL CX                              → AX = 2D6 * 7 (row index into cluster table)
    ES = UInt16[DS, 0x5652]              ← data segment (reload)
    BL = ES:[SI + 0x2EE4]               ← cluster column index (record +0x0C)
    BH = 0
    BX += AX                             → BX = column + 2D6*7
    ES = UInt16[DS, 0x566C]              ← cluster table segment
    AL = ES:[BX + 0x2E5E]               ← number of hits from table
    AH = 0
    IMUL [BP-0x7C]                       → total = hits × per_missile_damage
    [BP-0x7C] = AX
```

**Cluster hits table** at `DS:[0x566C]→0x2E5E`:

```
    Rows:    11 rows indexed by 2D6-2 (2,3,4,...,12)
    Columns: 7-byte stride; column = weapon flag (0-8; flag <= 1 takes the
             single-shot path, bit 7 the personal-weapon path)
    Stride:  7 bytes per row (flat 93-byte table, indices 0-92)
    Cell:    uint8 = number of missiles that hit

    Total damage = cell_value × per_missile_damage
    Applied as single value to ONE hit location
```

---

#### 7.3 To-Hit Check (lines 4694-4708)

```
    FarCall to 0000:30DD (2D6 roll)     → AX = 2..12
    CMP AX, [BP-0x30]                   ← compare with TN (target number)
    JL → MISS
    JMP → HIT
```

**On MISS** (lines 4709-4734):
```
    Display miss message (segment 0x3EDE)
    [BP-0x56] = 0    ← miss flag
    [BP-0x7C] = 0    ← zero damage
    Check unit visibility at ES:[0x5662]:0x32AE[unit]
    → if visible, set up return fire check
```

**On HIT** (lines 4953-4985):
```
    Display hit message (segment 0x3EE7)
    [BP-0x56] = 1    ← hit flag
    → falls through to damage application
```

---

#### 7.4 Hit Location Selection

See **§6.8** (canonical). The selected `[BP-0x60]` offset indexes the 125-byte mech record's
armour/structure bytes at `0xC724 + unit_id*125 + offset`.

---

#### 7.5 Armor Read and Damage Application Entry (lines 5040-5079)

```
    AX = 0x7D
    IMUL [BP-0x0C]                 → unit_id * 125
    BX = AX
    ADD BX, [BP-0x60]              → BX = unit_id*125 + hit_location_offset
    ES = UInt16[DS, 0x5648]        ← story data segment
    AL = ES:[BX + 0xC724]          ← current armor value at hit location
    AH = 0
    [BP-0x52] = AX                 ← save armor value

    CMP [BP-0x7C], AX              ← compare damage vs armor
    JLE → normal damage path (§7.6)
    JMP → overkill damage path (§7.7)
```

The base address `0xC724` is the start of the story slot state array (Eq_107947, stride 0x7D). The 125-byte struct stores 11 armor locations (starting at offset 0x11 in the struct), 8 internal structure slots (offset 0x1C), and ammo bins (offset 0x27). The hit location offset `[BP-0x60]` indexes into these:
- `0x00-0x10`: Name/slot metadata (not armor)
- `0x11-0x1B`: CurrentArmour[11] (11 bytes, locations 0-10)
- `0x1C-0x23`: CurrentStructure[8] (8 bytes, locations 0-7)
- `0x24-0x27`: Actuators[4]
- `0x28`: EngineHeatSinks
- `0x29-0x32`: CurrentAmmo[10]

The comparison at line 5070 uses offset range 0x1C-0x23 and 0x1F/0x20 for special handling, confirming these as internal structure slots.

---

#### 7.6 Normal Damage Path (damage <= armor, lines 5080-5168)

```
    // At label 0x5116:
    CMP [BP-0x7C], [BP-0x52]   → if damage == armor:
        // Exact armor depletion: check if hit location is internal structure
        CMP [BP-0x60], 0x1C    → structure slot 0?
        JZ → set flag
        CMP [BP-0x60], 0x21    → structure slot 5?
        JNZ → skip
        // Set internal damage flag at [0x5676]:0x3986
        ES = UInt16[DS, 0x5676]
        ES:[0x3986] = 1

    // Apply damage subtraction
    AL = [BP-0x7C]             ← damage value
    CX = AX
    BX = unit_id * 0x7D + [BP-0x60]
    ES = UInt16[DS, 0x5648]
    ES:[BX + 0xC724] -= CL     ← subtract damage from armor

    [BP-0x7C] = 0              ← reset damage accumulator

    // Critical/internal damage check
    CMP [BP-0x60], 0x1C
    JL → skip (not internal structure)
    CMP [BP-0x60], 0x23
    JG → skip (not internal structure)
    // Range [0x1C-0x23]: internal structure hit
    PUSH [BP-0x60]
    PUSH [BP-0x0C]             ← unit_id
    CALL ghidra_guess_1000_0BBB_10BBB  ← critical/destruction handler
    ADD SP, 4

    // Post-critical check
    CMP [BP-0x60], 0x1F
    JZ → continue_special
    CMP [BP-0x60], 0x20
    JZ → continue_special
    JMP → exit_path
```

---

#### 7.7 Overkill/Overflow Damage Path (damage > armor, lines 5269-5402)

```
    // At label 0x51C4:
    AX = [BP-0x52]                 ← original armor value
    [BP-0x7C] -= AX                ← excess = damage - armor (carries to next slot)

    // Zero out armor at this location
    BX = unit_id * 0x7D + [BP-0x60]
    ES = UInt16[DS, 0x5648]
    ES:[BX + 0xC724] = 0           ← armor destroyed

    // Check if this location had armor > 0 (was worth processing)
    CMP [BP-0x52], 0
    JZ → skip_critical              ← no armor to begin with

    // Same internal structure check as normal path:
    CMP [BP-0x60], 0x1C
    JZ → call_critical
    CMP [BP-0x60], 0x21
    JNZ → skip_critical

    // Set internal damage flag for structure slots
    ES = UInt16[DS, 0x5676]
    ES:[0x3986] = 1

    // Call critical/destruction handler for range [0x1C-0x23]
    PUSH [BP-0x60]
    PUSH [BP-0x0C]
    CALL ghidra_guess_1000_0BBB_10BBB
    ADD SP, 4

    // After critical: check for mech destruction
    PUSH [BP-0x60]
    CALL ghidra_guess_1000_0B32_10B32   ← advance to next slot
    ADD SP, 2
    [BP-0x60] = AX                       ← new hit location

    // Destruction check branch:
    CMP [BP-0x28], 0              ← combat slot 0?
    JZ → check_mech_destroyed
    JMP → exit

    // If target's combat slot is 0 AND [BP+0x6] != 0 → unit destroyed
    // Calls ghidra_guess_0000_EAEE_0EAEE for destruction handling
```

---

#### 7.8 Damage Overflow Loop (lines 5403-5414)

After both normal and overkill paths converge at `label_1000_524A_1524A`:

```
    CMP [BP-0x7C], 0              ← check remaining damage
    JZ → exit (all damage applied)

    // Still have damage — loop back to apply to next slot
    JMP → label_1000_50C3_150C3   ← re-enter damage loop
```

The loop entry at `0x50C3` (line 4986):
```
    AX = 0x7D
    IMUL [BP-0x0C]               → unit_id * 125 stride
    BX = AX
    ES = UInt16[DS, 0x5648]
    CMP ES:[BX + 0xC724], 0xFF   ← check sentinel (0xFF = slot end)
    JNZ → continue
    JMP → exit (no more valid slots)

    CMP [BP-0x48], 0xB           ← weapon slot counter == 0xB (Inferno)?
    JNZ → skip_special
    // Inferno special handling:
    ES = UInt16[DS, 0x5674]
    ES:[BX + 0xD576] = 3         ← arm the target's heat-surge counter (§24.2/§27.2)
    [BP-0x34] = 0                ← reset counter
    [BP-0x7C] = 0                ← damage := 0 (Inferno does no direct damage)

    // Falls through to armor read at §7.5 with new [BP-0x60]
```

The overflow loop allows damage to **punch through** armor into internal structure, and from one body part to the next. A weapon that does 25 damage to a location with 8 armor will:
1. Armor = 0 (8 absorbed)
2. Excess = 17 → applied to next location (internal structure at offset 0x1C+)
3. If internal structure is depleted, continues to next slot

---

#### 7.9 Critical Hit Propagation (Grid Adjacency)

**Function:** `unknown_19EF_11BB_1B0AB`
**File:** `GeneratedCode18.cs` (lines 4354-4653)
**Segment:Offset:** 19EF:11BB (linear 0x1B0AB)

Called from `unknown_19EF_1886_1B776` which iterates 9 body part pairs:

| Iteration | SI (source) | DI (dest) | Body Location |
|-----------|-------------|-----------|---------------|
| 1 | 0x564 | 0x324 | Right Arm |
| 2 | 0x5A4 | 0x364 | Right Leg |
| 3 | 0x5E4 | 0x3A4 | Right Torso |
| 4 | 0x624 | 0x3E4 | Head |
| 5 | 0x664 | 0x424 | Center Torso |
| 6 | 0x6A4 | 0x464 | Left Arm |
| 7 | 0x6E4 | 0x4A4 | Left Leg |
| 8 | 0x724 | 0x4E4 | Left Torso |
| 9 | 0x764 | 0x524 | Center Torso (rear) |

**Structure:** 6×6 grid with width 8 (±1, ±8 neighbor offsets)

**Operations per cell:**
1. Reads byte at `[SI]`, `[SI-1]`, `[SI+1]`, `[SI-8]`, `[SI+8]`
2. Compares current cell value with neighbors
3. Sets bits in `[DI]`:
   - Bit 0x8 = destroyed status
   - Bit 0x4 = neighbor match
   - Bit 0x2 = secondary/transfer flag

**Purpose:** When a critical slot is destroyed (e.g., an ammo bin or gyro), the grid propagates destruction status to adjacent slots within the same body location. The 6×6 grid maps to the critical slot layout (BattleTech mechs have 6-12 critical slots per location).

Also called by helper sub-functions:
- `unknown_19EF_12BA_1B1AA` — single-slot grid evaluation
- `unknown_19EF_12F2_1B1E2` — multi-slot comparison
- `unknown_19EF_12D9_1B1C9` — slot scroll/rotate variant

---

#### 7.10 VGA Impact Visual Effect → `engine/viewport.md`

The impact/VFX **rendering** (VGA `0x3CE` Set/Reset + Bit Mask, `0xA452`/`0xA454`/`0xA456`,
13-frame splash loop) is engine rendering, moved to
[`engine/viewport.md`](engine/viewport.md) ("Impact VFX"). Combat calls it after damage is applied.

---

#### 7.11 Slot Advance Function

**Function:** `ghidra_guess_1000_0B32_10B32`
**File:** `GeneratedCode10.cs` (lines 4074+)
**Segment:Offset:** 1000:0B32 (linear 0x10B32)

Called with the current hit location offset as argument, returns the next location to process:

```
    // Jump table dispatch based on input offset:
    if offset in [0x11..0x18]:     ← armor slots 0-7
        return offset + 0xB        ← maps to corresponding internal structure slot

    offset -= 0x19                 ← after armor range
    if offset > 0xA:
        return original_value      ← out of range, return unchanged

    // For offsets 0x19-0x23 (internal structure range):
    BX = offset * 2
    switch CS:[BX + 0x118E]:       ← jump table at code segment
        case ...: return next_offset
```

**Purpose:** Determines the sequence of body locations that excess damage flows through. When armor at `offset 0x11` is depleted, the next damage goes to `offset 0x11+0xB = 0x1C` (the corresponding internal structure). Within the internal structure range (0x1C-0x23), a jump table defines the traversal order.

---

#### 7.12 Phase 3 Combat Stage Function — `unknown_19EF_1DF8_1BCE8` and Variants

**File:** `GeneratedCode19.cs` (lines 1192-1462) — function `unknown_19EF_158C_1B47C`

This is the **primary damage phase function** (Phase 3 in the combat loop). It:

1. Decrements the cursor/phase counter at `0xA44D` (see §7.13)
2. On counter underflow (AL goes negative):
   - Resets counter: AH -= 0x10, AL = 0x7F → writes back to `0xA44D`
   - Calls `unknown_19EF_0BFB_1AAEB` for each of the 9 body part pairs
   - Calls `unknown_19EF_1886_1B776` (critical transfer) on iterations 3 and 9
   - Writes animation/sparkle data to `0x9F3` buffer:
     ```
     [0x9F3] = 0x100 or 0x706     ← sparkle/animation type
     [0x9F5] = 0x01               ← animation frame
     Coordinates packed from A44B/A44D:
         AL = ((A44D | A44B) >> 8) - 0x11
     ```

The 0x9F3 buffer is consumed by the rendering code in `GeneratedCode2.cs` (segment 0170), which iterates 3 entries, reads `0x9F3`/`0x9F6`/`0x9F3`, draws damage sparkles, and sets each consumed entry to 0xFF.

The sibling functions handle specific phase transitions:
- `unknown_19EF_163B_1B52B` — increments the `0xA44D` counter (phase advance, edge detection)
- `unknown_19EF_16E3_1B5D3` — decrements the `0xA44B` counter (X coordinate adjust)
- `unknown_19EF_17C5_1B6B5` — increments the `0xA44B` counter (X coordinate adjust)

---

#### 7.13 The 0xA44B/0xA44D Packed Cursor/Counter Register

`DS:[0xA44B]`/`DS:[0xA44D]` are **dual-purpose**.

- **As cursor coordinates** (world map / text): low byte = sub-tile X/Y, high byte = tile column/row;
  `tile_x = (A44B & 0x7F) >> 1`. Canonical in
  [`engine/input-navigation.md`](engine/input-navigation.md) ("Cursor system").
- **As phase/action counters** (combat-specific): `0xA44D` low byte = combat sub-phase counter
  (decremented by the phase function); `0xA44B` low byte = action/weapon slot counter. Overflow: when
  the low byte underflows (sign flag), the high byte decrements by `0x10` and the low byte resets to
  `0x7F`.

---

### 10. RNG IMPLEMENTATION

See §16 below for the full RNG specification (rotate-through-carry byte roller, state aliasing across
segments, and the 2D6 roll built on top of it).

---
### 11. POST-FIRE CLEANUP

**Function:** `unknown_19EF_1DF8_1BCE8`
**Segment:Offset:** 19EF:1DF8 (linear 0x1BCE8)

Handles state cleanup after a unit completes its fire phase:
- Updates unit action status
- Possibly checks for unit destruction
- Advances to next unit in the loop

---

### 12. COMBAT STATE & MODE FLAGS

> **Corrected (2026-09-28, refined 2026-12-17).** Earlier this section presented `w4FBA` as the "combat state machine".
> That is wrong: **`w4FBA` is the boot-time graphics-adapter index** (0=CGA, 1=Tandy, 2=EGA/VGA, 3=MCGA),
> written only in the `0D27` boot chain and never during gameplay. `w4FBC` is written in
> building/menu/asset-loader paths (`0800`, `0DAB`, `135D`, `1467`, `1CD3`), **not** in
> `183B:000A`, and is read only in `1F3D:049D`'s `w4FBA==0` CGA `0163` decode tail (inert on
> EGA/VGA; live EGA `w4FBC=1` still has the 104-px left panel). The actual combat **phase**
> machine is §1 / `CombatManager`.

- **Screen layout on entering combat**: unchanged fixed geometry (left panel 104 px + map region 216 px; no `w4FBC` screen switch; see [`engine/viewport.md`](engine/viewport.md)).
- **Combat phases / state**: §1 Overall Combat Flow, §7 damage pipeline, §13 data structures.
- **Story-driven encounters** (props `0x1F` citadel attack, `0x20` multi-step): canonical in
  [`story/story-system.md`](story/story-system.md) §17.5–§17.6.

---

### 13. DATA STRUCTURES REFERENCE

#### Unit Position/Status Arrays (Segment from DS:0x5590/0x5592 range)

| Address | Type | Elements | Description |
|---------|------|----------|-------------|
| `ES:[ID*2 + 0x4004]` | uint16 | 24+ | Unit X coordinate |
| `ES:[ID*2 + 0x4036]` | uint16 | 24+ | Unit Y coordinate |
| `ES:[ID*2 + 0x406A]` | uint16 | 24+ | Unit status (0=dead/inactive) |
| `ES:[0x40B4 + slot*0x18]` | byte×24 | per-unit row | 24 | Unit movement path row (12 signed dx,dy pairs; 0x02=empty; not fog) |
| `ES:[0x40B5]` | uint16 | per-unit | Unit secondary property |

#### Cursor/Target Position

| Address | Segment Source | Description |
|---------|----------------|-------------|
| `ES:[0xA44B]` | DS:0x5582 | Cursor/target X coordinate |
| `ES:[0xA44D]` | DS:0x5584 | Cursor/target Y coordinate |

Combat state at 0xA44B/0xA44D is saved/restored around the combat handler invocation.

#### Weapon Data Table (stride = 17 bytes = 0x11)

> ✅ **Field layout verified 2026-09-29 (WIP C5).** The 33-record definition table lives at
> `UNBTECH.exe` file offset `0x3D088` / runtime `DS:0x2ED8`. The old "instance table at
> `DS:[0x5652]:0x2EE4`" is the **same table** — `[0x5652]` holds the data-segment value, so
> `0x2EE4` is just `record + 0x0C`. Full verified layout + the reader are in **§21**.
> (The earlier "shifted-by-one" warning is resolved: the table base is `0x2ED8`, so damage is `+0x0B`.)

| Field | Offset | Description |
|-------|--------|-------------|
| Name | +0x00 | 10 bytes, ASCII null-padded |
| _(unused)_ | +0x0A | uint8 — always 0x00, never read |
| **Damage (per-missile for cluster)** | **+0x0B** | uint8 |
| **Flags / cluster column** | **+0x0C** | bit 7 = personal/infantry weapon; bits 6-0 = cluster column / burst (1 = single-shot) |
| **Heat / min range** | **+0x0D** | high nibble = minimum range, low nibble = heat per shot |
| **Range bands** | **+0x0E** | bits 7-5 = short range, bits 4-0 = medium range |
| **Long range** | **+0x0F** | uint8 |
| Skill | +0x10 | uint8 (0=B&Blades, 1=Pistol, 2=Rifle, 3=Gunnery, 4=Kick) |

Access pattern: `BX = weaponSlot * 0x11`, then `DS:[BX + 0x2ED8]` (name) / `DS:[BX + 0x2EE3..0x2EE8]` (fields)

#### Mech/Unit State Array (stride = 0x7D = 125 bytes, Eq_107947)

Canonical layout: [`formats/memory-map.md`](formats/memory-map.md#mech-data-format-125-bytes-each-stride-07d).
Verified rows only: Name `+0x00` (16 B), Tonnage `+0x10`, CurrentArmour `+0x11..+0x1B`,
CurrentStructure `+0x1C..+0x23`, CurrentActuators `+0x24..+0x27` (partly verified),
crit bands `+0x33..+0x55` (per-location start/len in §7.14.1), MaxArmour `+0x56..+0x60`,
MaxStructure `+0x61..+0x68`. Ammo/heat-sink/walk/jump offsets remain unverified.

#### Combat State Arrays (at segment from DS:0x5648)

| Symbol | Size | Description |
|--------|------|-------------|
| `aD457` | 64 | Marker/tile id (0x7C/0x7E/0x7F/0x80/0x81/dynamic; bit0 toggles for 0x7C–0x7F animation) |
| `aD497` | 64 | Packed high bits: low nibble = X bits 8–11, high nibble = Y bits 12–15 (183B:27C9 stores high byte of wordA\|wordB) |
| `aD4D7` | 64 | X low 7 bits (`wordA & 0x7F`) |
| `aD517` | 64 | Y low 7 bits (`wordB & 0x7F`) |
| `tD557` | 2 | Next-slot counter (word increment; low byte compared/written; wraps to 0 after 0x3F) |

#### To-Hit Target Number

- The to-hit target number is built in `[BP-0x30]` throughout the combat loop
- Initial value = `targeting_return * 2 + 4` (maps range band to base TN)
- Weapon type 0x20 (kick) overrides to TN=3
- Accumulates skill, attacker/target movement, heat, and story state modifiers
- Final comparison: `2D6_roll >= [BP-0x30]` → hit

---

### 14. COMBAT PHASE MAPPING TO TABLETOP BATTLE TECH

The game implements a simplified version of the tabletop BattleTech rules:

| Tabletop Phase | Game Implementation | Status |
|----------------|-------------------|--------|
| **Initiative** | Slot-based turn order (sequential 0..23) rather than dice-off. Player mechs 0-3 + player infantry 4-11; enemy mechs 12-15 + enemy infantry 16-23 (fork boundaries + live slot-5 trace; §23.4) | Confirmed |
| **Movement** | Direction calculation via `unknown_19EF_0971_1A861`. Walk/Jump MP fields (offsets unverified; memory-map) | Confirmed |
| **Weapon Attack** | Per-body-part weapon mounts checked via 9-location loop (0x564 stride 0x40) | Confirmed |
| **To-Hit Roll** | 2D6 roll via `ghidra_guess_0000_30DD_030DD` (rejection-sampled D6 1-6). TN = base (action_code*2+4) + attacker movement mode (order byte0 at 0x32C6 +1: stationary 0/walk +1/run +2/jump +3) + target movement (table 0x2D1A[target moved steps]) + heat (thresholds at 8/13/17/24 → +1 each) + story state (+2 if citadel attacked) − pilot skill byte (weapon +0x10 skill class → unit record [4+class], 1AE8:071B-0747) + target terrain/cover modifier (0x32AE signed >>3 mech / >>1 infantry; legacy heat_vis name). Kick sets base 3 + actuator popcounts; roll < TN = miss | CONFIRMED v30/v31 (full-loop capture; no terrain TN term beyond 0x32AE) |
| **Hit Location** | 9 body part pairs processed in `unknown_19EF_1886_1B776` (RA, RL, RT, HD, CT, LA, LL, LT, CTR). RNG & 0x8 selects 1 of 2 hit location variants | Confirmed |
| **Damage** | Full pipeline: weapon definition load → per-missile damage → cluster hits table (2D6×7 + col → segment 0x566C:0x2E5E) → total = hits × per-missile → armor subtraction at `C724 + unit_id*125 + offset` → overflow to next slot | Fully mapped (§7) |
| **Critical Hits** | Grid adjacency `unknown_19EF_11BB_1B0AB` handles slot→slot transfer | Confirmed |
| **Heat** | Heat thresholds at `ES:[BX+0x6E]` (player) or `0x66` (enemy). 8/13/17/24 → cumulative +1 TN penalty each. Heat pool at `ES:[BX+0x92]` (player) / `0x8A` (enemy) accumulates weapon heat from definition byte `0x2EE5 & 0x0F` | Confirmed |
| **Ammo** | Definition byte `ES:[SI+0x2EE4]` (stride 0x11) is the **class/cluster** byte, not a shots count. Ammo lives entirely on the mech struct: `0x2A02:C74B + unit_id*125 + stage_counter` for players, `0x2A02:C5D4 + unit_id*0x11` burst cap for enemies. 0xFF = empty bin sentinel | Confirmed |
| **AI Targeting** | Data-driven: story state properties 0x33-0x55 encode target preferences. `ghidra_guess_1000_0AB2_10AB2` selects n-th valid target matching stage counter | Confirmed |
| **Destruction** | Unit status at 0x406A set to 0 when destroyed | Confirmed |

#### 7.14 Mech Destruction / Kill Chain

The game uses a multi-layered destruction system spanning critical hit propagation, ammo explosion, overkill marking, path-array clear, and unit removal. Three key functions implement this pipeline:

---

##### 7.14.1 Critical/Structure Handler — `0FAE:11AB` (file `0x128BB`; verified 2026-12-17)

> **Correction (2026-12-17):** the earlier Ghidra-derived `1000:0BBB` / "ammo explosion"
> text was a different routine and mislabeled this path. The handler called from `1465:0BDE`
> (site 1) and `1465:0C8D` (site 2) is **`0FAE:11AB`**. It never reads or writes ammo; its
> message string is `"\rCritical!"` and the `0x4586` cell is a critical-notification flag.

**Args:** `[BP+6]` = unit/combat slot; `[BP+8]` = location offset `0x1C..0x23` (the caller has
already subtracted damage from the matching structure byte).

1. **Overkill flag:** `BX = 0x7D*unit + loc`; reads `story[BX + 0xC724]` (`record[loc]`, i.e.
   `CurrentStructure[loc-0x1C]`) using `ES=[0x558E]`; if zero sets `[BP-4]=1`.
2. **Roll/budget:** rolls 2D6 (`017D:19DD`); `[BP-0xA]` starts at **1**; if roll >= 8,
   `budget = ((roll-8)>>1)+1` (10-11 -> 2, 12 -> 3; roll < 8 leaves 1).
3. **Message path:** if `DS:[0x2E38] != 0` and `budget != 0`: calls `17D3:0281(4)` (font),
   prints `DS:0x315E` = `"\rCritical!"` via `0FAE:1DAB` -> `17D3:03F5`, sets
   `ES=[0x55B4]; ES:[0x4586]=1`. **C (2026-12-28a):** `battle_crit_handler` now sets
   `b->flag_4586 = 1` when `b->combat_messages` (`DS:2E38` mirror) is nonzero and
   `budget != 0`, before the overkill branch; `loop_battle_view_draw` already renders
   DS:0x315E while the flag is set. `battle_init` defaults `combat_messages=0` (BSS/None)
   because the `183B:24F0` messages-menu prompt/outcome wiring and live GAME5 `[2E38]`
   value are still OPEN; tests stage 1/2. The `0x4586` cross-shot clear lifecycle remains
   per `1AE8:0D09` (clear only when `3986!=0`) + kill cleanup.
4. **Overkill branch (`[BP-4] != 0`):** `budget = 0`; `start = table[0x316E + loc]` (effective
   table `0x318A`: loc `1C->33, 1D->3A, 1E->4F, 1F->55, 20->53, 21->41, 22->48, 23->51`),
   `len = table[0x3176 + loc]` (effective `0x3192`: 7,7,2,1,2,7,7,2). For `i in 0..len-1`:
   if `story[record + start + i] != 0` then `|= 0x80`. Then clear actuator nibbles:
   loc `1C`: record `+0x24 &= 0x0F`; `1E`: `+0x24 &= 0xF0`; `21`: `+0x25 &= 0x0F`;
   `23`: `+0x25 &= 0xF0`.
5. **Location jump table (`CS:0x15E2`, index `loc-0x1C` -> `1525,14ED,1422,12F6,13B5,1525,14ED,1422`):**
   while `budget != 0`:
   - **`1C`/`21`** (actuator byte `+0x24`/`+0x25`, band `+0x33`/`+0x41` len 7): if actuator high
     nibble is 0 and the band has no unprotected byte (`0x15FA == 0`), `budget=0`; else roll
     19F3. Roll <3 or high nibble 0 -> `163E` marks one unprotected band byte and `budget -= 1`.
     Otherwise test actuator against `DS:[roll+0x317A]` (`roll 3..6 -> 0x80,0x40,0x20,0x10`);
     if no matching bit retry without budget change; else clear it with `DS:[roll+0x3182]`
     (`0x7F,0xBF,0xDF,0xEF`) and `budget -= 1`.
   - **`1D`/`22`** (band `+0x3A`/`+0x48` len 7): if `15FA` count is zero `budget=0`; else `163E`
     marks one byte and `budget -= 1`.
   - **`1E`/`23`** (actuator `+0x24`/`+0x25`, band `+0x4F`/`+0x51` len 2): same shape using low
     nibble, mask table `DS:[roll+0x316A]` (`roll 3..6 -> 0x08,0x04,0x02,0x01`), clear table
     `DS:[roll+0x3172]` (`0xF7,0xFB,0xFD,0xFE`).
   - **`1F`** (roll 19F3): 1/6 -> if record `+0x78 == 0` retry, else set `+0x78=0xFF`,
     `budget -= 1`; 2/5 -> if `+0x77 >= 2` retry, else inc `+0x77`, `budget -= 1`; 3 ->
     `budget=0`, record `+0x1F=0`, `ES=[0x55B2]:0xE484=1`; 4 -> `163E(+0x55, 1)`,
     `budget -= count`.
   - **`20`**: roll 19F3; >3 -> `163E(+0x53, 2)`, `budget -= count`; else roll again:
     <=3 -> `budget -= 1`, inc `+0x76`, if `>=2` then `budget=0`, record `+0x20=0`,
     `ES:[0xE484]=1`; >3 -> `budget -= 1`, inc `+0x75`, if `>=3` then same destruction tail.
6. **Helpers:** `15FA(start,len)` counts band bytes that are nonzero and have bit 7 clear.
   `163E(start,len)` returns 0 if that count is 0; otherwise draws one raw `19FC:0BC0` byte,
   starts at `RNG & 3`, scans cyclically, sets `|= 0x80` on the first unprotected nonzero byte,
   returns 1.

**Key details (verified):**
- Crit/structure bands are record `+0x33..+0x55` per location (`+0x33` 7 = 1C, `+0x3A` 7 = 1D,
  `+0x41` 7 = 21, `+0x48` 7 = 22, `+0x4F` 2 = 1E, `+0x51` 2 = 23, `+0x53` 2 = 20,
  `+0x55` 1 = 1F).
- `0xC748`/`0xC749` are record `+0x24`/`+0x25` (`CurrentActuators[4]`). Nibble clears happen
  only on the overkill branch.
- No ammo fields are accessed (ammo struct offsets are an open audit, §19); the message
  print/`0x4586` side effect is now modeled in C under the `combat_messages` gate (above);
  `24F0` prompt/default wiring remains OPEN.

---

##### 7.14.2 Overkill/Destruction Flow (Caller in GeneratedCode13.cs)

> **2026-12-17 correction:** the handler calls labeled `ghidra_guess_1000_0BBB` here are
> `0FAE:11AB` (see §7.14.1); `0x4586` is a critical-notification flag, not an ammo-explosion
> flag. The old Ghidra details below are superseded where they disagree with §7.14.1.

**File:** `GeneratedCode13.cs:5140-5390`

This is the main combat loop's damage application path. After armor is depleted at offsets 0x11-0x18 and damage overflows to structure offsets 0x1C-0x23:

```
; --- First critical handler call ---
if [BP-0x60] in range 0x1C..0x23:
    ghidra_guess_1000_0BBB_10BBB(loc_offset=[BP-0x60], unit_id=[BP-0xC])

; --- Special story state property handling ---
if [BP-0x60] == 0x1F OR [BP-0x60] == 0x20:   ; story state props
    BX = unit_id * 0x7D + [BP-0x60]
    ES = [0x5648]
    if ES:[BX + 0xC724] == 0:                  ; property byte just zeroed?
        ghidra_guess_0000_F565_0F565([BP-0x28])  ; special handler
        [BP-0x3A] = 1
        ES = [0x564C]
        ES:[0x4586] = 0                         ; clear ammo explosion flag
        if [BP-0x28] == 0 AND [BP+0x6] != 0:   ; target is slot 0 AND frame OK
            ghidra_guess_0000_EAEE_0EAEE()      ;  ← clear whole path-step array (1467:0D7E; NOT fog)

; --- Second pass: zero the byte and check again ---
[BP-0x7C] -= [BP-0x52]                          ; subtract damage accumulator
BX = unit_id * 0x7D + [BP-0x60]
ES = [0x5648]
ES:[BX + 0xC724] = 0                            ; explicitly zero the structure byte

if [BP-0x52] > 0 AND ([BP-0x60] == 0x1C OR [BP-0x60] == 0x21):
    ES = [0x5676]
    ES:[0x3986] = 1                             ; CT destroyed flag

; --- Second critical handler call (for overkill) ---
if [BP-0x60] in range 0x1C..0x23:
    ghidra_guess_1000_0BBB_10BBB(loc_offset=[BP-0x60], unit_id=[BP-0xC])

; --- Slot advance for next body part ---
AX = ghidra_guess_1000_0B32_10B32(loc_offset=[BP-0x60])
[BP-0x60] = AX                                  ; advance to next location

if ES:[0xE484] != 0:                            ; story property 0x20 completed?
    ghidra_guess_0000_F565_0F565([BP-0x28])     ; trigger follow-up
```

**Destruction trigger conditions:**
1. A structure location in range 0x1C-0x23 takes damage → first `0BBB` call
2. If location is 0x1F or 0x20 (story state properties), the byte being zeroed triggers special handling:
   - `ghidra_guess_0000_F565_0F565` is called with the target combat slot
   - `ES:[0x4586]` is cleared (reset ammo explosion flag)
   - **Path-step array is fully cleared** (all 576 bytes at `40B4`, `1467:0D7E`) when target is slot 0 and frame condition is met — not a fog grid
3. The byte is explicitly zeroed in the story data segment
4. If CT (0x1C or 0x21): global CT destroyed flag at `ES:[0x3986]` is set
5. Second `0BBB` call marks all overkill targets
6. Slot advance function moves to next body part
7. If `ES:[0xE484] != 0` (story property 0x20 multi-step complete): follow-up trigger

---

##### 7.14.3 Path-array clear on kill — `1467:0D7E` (`ghidra_guess_0000_EAEE_0EAEE`)

**File:** `GeneratedCode9.cs:3444-3534`
**Segment:Offset:** 0000:EAEE (linear 0xEAEE)

Parameters: none (self-contained)

```
; Stack frame setup
unknown_19EF_2FDC_1CECC(4)     ; stack check

; Double loop: clear all 24×24 = 576 bytes of the per-unit path-step array
for row in 0..0x17 (0 to 23):
    for col in 0..0x17 (0 to 23):
        ES = [0x5542]                     ; combat state segment selector
        ES:[row * 0x18 + col + 0x40B4] = 0   ; zero path-step bytes (24 slot rows × 24 B)
```

**Key details:**
- This clears the entire `[55D8]:0x40B4..0x42F3` array (24 slots × 24 bytes; row stride 0x18 to 0). It is **not** a fog grid: each 24-byte slot row holds up to twelve signed `(dx,dy)` path-step pairs written by `183B:193B` and consumed by `183B:1774` (path glyphs) and `1AE8:1037` (movement animation); `0x02` is the empty sentinel (initialized by `183B:000A`).
- Called from `1AE8:0C3C` when the destruction logic detects a kill on combat slot 0 in specific conditions (frame count check).
- No combat fog-of-war grid exists in the code; the old "twin 12×24 fog grids" label is retired.

---

##### 7.14.4 Unit Kill Handler — `ghidra_guess_0000_EB34_0EB34`

**File:** `GeneratedCode9.cs:3536-4243+`
**Segment:Offset:** 0000:EB34 (linear 0xEB34)

Parameters: `[BP+0x6]` = unit_id

Called from `GeneratedCode12.cs:727` in the combat phase dispatch when specific unit type conditions are met:

```
; Phase 1: Store AI target preferences to local array
for offset in 0x33..0x56 (12 bytes = AI target pref table):
    val = ES:[BX + 0xC724]              ; from story data
    val &= 0x7F                         ; strip destroyed bit
    if val in range 0x10..0x20:         ; valid target slot?
        local_array[i++] = val

; Phase 2: Story state checks
if ES:[BX + 0xC79B] == 1:               ; b0057 = 1 (citadel attacked)
    display_string(0x292D)               ; "destroyed" text variant
    unknown_18AD_0259_18D29()           ; sound/effect
    unknown_17C6_0388_17FE8()           ; state cleanup

if ES:[BX + 0xC79B] == 2:               ; b0057 = 2 (post-attack)
    display_string(0x2964)               ; different text variant
    unknown_18AD_0259_18D29()
    unknown_17C6_0388_17FE8()
    goto exit

; Phase 3: Death processing
display_string(0x29A3)                   ; death message
ghidra_guess_1000_3224_13224(unit_id, 1) ; clear unit state
fn(local_array) → computes X/Y params   ; position for death animation
ES:[0x56] = computed_value               ; death animation param 1
ES:[0x52] = other_value                  ; death animation param 2
unknown_17C6_0281_17EE1(5)              ; explosion visual 2
unknown_17C6_0004_17C64(0)              ; reset
unknown_17C6_0388_17FE8()               ; cleanup
unknown_0170_28A2_03FA2()               ; render update
display_string(0x29BE)                   ; death text

; Phase 4: Per-combat-slot cleanup
for slot in 0..0xB (12 combat slots):
    ES = [0x5552]
    ES:[0x37FE] = 1 or 8 or 2           ; death animation type
    weapon_idx = local_array[0] & 0x7F
    display_weapon_name(weapon_idx)      ; "destroyed by X"
    ES:[0x3748] = 0xB                    ; animation timer

    if bit 7 of local_array[0] set:
        display_string(0x29D9)           ; "Destroyed!" text
        ES = [0x554A]
        ES:[slot + 0x3800] = 0xFF        ; mark slot dead in combat
    else:
        ; Ammo/inventory cleanup path...
```

**Call site** (`GeneratedCode12.cs:700-727`):
Called when `[BP-0xA] >= 4` (combat unit type threshold) AND one of:
- `[BP-0xC] == 2` (enemy mech type)
- `[BP-0xC] == 6` (player unit type)
- `[BP-0xA] >= 4 AND [BP-0xC] == 4` (enemy infantry type)

**Key details:**
- Extracts AI target preference table (offsets 0x33-0x56) into a local buffer — this identifies which enemy units the killed unit was targeting
- Checks story state `b0057` (at `0xC79B`) for citadel-attack phase to select death text variant
- Computes animation parameters from the target preference array — used for death animation positioning
- Sets per-combat-slot destroyed markers at `ES:[0x3800 + slot]` to `0xFF` for the killed unit
- The `ES:[0x37FE]` value (1/8/2) controls which death animation type plays
- `w4FBA` check influences animation type — adapter CGA (0) forces type 2 animation

---

##### 7.14.5 Complete Destruction Sequence Summary

```
Phase 1: Critical Handler
  └→ ghidra_guess_1000_0BBB_10BBB(unit_id, loc_offset)
      ├─ Check if structure byte already 0
      ├─ Roll 2D6 for ammo explosion check (≥8 → mult 1-3)
      ├─ Ammo explosion visual + text (if enabled)
      ├─ Overkill: mark combat segment slots with bit 7
      └─ CT/Head: clear actuator nibbles at 0xC748/0xC749

Phase 2: Post-damage processing
  ├─ If story state (0x1F/0x20) zeroed: call F565 handler
  ├─ Clear ES:[0x4586] (ammo explosion flag)
  ├─ If slot 0 killed: ghidra_guess_0000_EAEE_0EAEE() (1467:0D7E)
  │     └─ Clear all 24×24 path-step bytes at 40B4 to 0
  ├─ Zero the structure byte at story data segment
  ├─ If CT (0x1C/0x21): set ES:[0x3986] = 1
  └─ Second call to 0BBB for overkill marking

Phase 3: Slot advance
  └─ ghidra_guess_1000_0B32_10B32 → next body part

Phase 4: Unit kill handler (conditionally)
  └─ ghidra_guess_0000_EB34_0EB34(unit_id)
      ├─ Snapshot AI target preferences
      ├─ Check story state for death text variant
      ├─ Display death message + animation
      ├─ Set ES:[0x37FE] death animation type (1/2/8)
      ├─ Display "destroyed by [weapon]" text
      └─ Mark unit slot as 0xFF (dead) in combat segment
```

##### 7.14.6 Kill cleanup — `0EC0:0A35` (verified 2026-12-17; A6)

Full body in `reko/gencode-combat/spice86dumpListing.asm` (`0EC0:0A35`–`0C71`); arg
`[BP+6]` = dead combat slot. Ported to `btech-c` `battle_kill_cleanup` (`v14_kill_cleanup`).
Note: this routine does **not** touch the `40B4` array — the separate
`0000:EAEE` / `1467:0D7E` clear path (called from `1AE8:0C3C`) clears the
per-unit path-step array to 0; there is **no combat fog grid**. Earlier
"`0EC0:0A35` fog→0" and "twin 12×24 fog grids" notes conflated the path array
with fog.

- **State writes (in order):**
  1. `[0x406A + slot*2] = 0` (unit status / alive word); `btech-c`: `alive = 0`.
  2. `[0x393C + slot*2] = 1` (wreck marker; `%3954 + i*2` is the same array at
     index `12+i`); `btech-c`: `marker_393c = 1`.
  3. `0x3800` target-table scan: outer `row = 0..0x17` (24), inner `col = 0..0xB`
     (12), address `0x2A0F:0x3800 + 12*row + col`; `AL = byte; cbw; cmp AX,slot`;
     if equal store `0xFF` (only exact slot-value matches; 0x80-flagged cells do
     not match). `btech-c`: `target_table[24][12]`.
  4. Story-slot cleanup: `idx = slot; if (slot >= 0x0C) idx -= 8`; copy
     `story[0xC724 + idx*0x7D + 0]` to `[0x323E + idx]` (wreck/name head table),
     then set `story[...+0] = 0xFF`. `btech-c`: `BattleState.wreck_type[idx]`,
     `BattleUnit.story_byte0 = 0xFF`, `occupied = 0`.
  5. `[0x4586] = 0` (crit notification) and `[0x3986] = 0` (internal-structure
     flag). `btech-c`: `flag_4586`, `flag_3986`.
  6. If room/dummy flag `[0xE48E] != 0`: `idx==4` sets story `0xC995=0xFF` and unit
     `[0x4084]=0`; `idx==5` calls helper `0EC0:0C72` (body not recovered in the
     trace listing; **open micro-item, outside the C combat library**).
  7. Text/render calls (`17D3:0281(4)`, `017D:28A2`, optionally `0FAE:1DAB` with
     `DS:0x2B6D`), omitted in C.
  8. If mapped `idx < 4` (party mechs only; enemy `idx>=4` skips):
     - read `story[+0x79]` primary owned-unit slot; if `!= 0xFF`: set
       `aC614[unit].+0x0C (C620) = 8` (unlink), `0x4072 + unit*2 = 1` (word),
       copy slot X from `0x4004 + idx*2` to `0x400C + unit*2` and Y from
       `0x4036 + idx*2` to `0x403E + unit*2`.
     - read `story[+0x7A]` secondary owned-unit slot; if `!= 0xFF`: same unlink +
       status, copy X+1 to `0x400C + unit*2`; if low byte after `+1` has bit
       `0x80` set, add `0x0080` to the word; Y copied from `0x4036 + idx*2`.
     `btech-c` models `infantry_records[unit][0x0C]`, `owned_status[8]`,
     `owned_x[8]`, `owned_y[8]`; source X/Y are the dead `BattleUnit`'s x/y.
  9. If `[0x5xxx]:0x015E < 5` call `0FAE:1DCC` (presentation/speed); then
     `[0x37FE] = 0x000F` (death animation type). `btech-c`: `death_anim_type = 0x0F`.
- **Callers:** `1465:0BF5-0C12` when structure loc `0x1F`/`0x20` just reached 0
  (also sets `[BP-0x58]=1` kill flag, clears `0x4586`, then the separate
  `1467:0D7E` path-array clear under its slot conditions); and `1465:0CA3-0CB2`
  after the `1122` location transfer when `E484 != 0`. `0EC0:0A35` is distinct
  from the `1000:5847` kill bundle (`0x406A=0`, `0x393C=1`, `C614[story]=0xFF`,
  display `0x7E`, `D55E=0`).
- **Quirks/open:** room/dummy `E48E` branch + `0EC0:0C72` body; exact semantics of
  `0x323E` and owned-unit status/position arrays in later flows; old
  `0000:EB34` Ghidra description (§7.14.4) is not this routine.

#### 7.14.3 Location→linked-slot map + `wE484` writer (`1631:1122`, verified)

`fn1631_1122` maps a hit-location byte to a linked slot id, and is the
**previously unknown writer of `wE484`** (closes the §7.14.2 open item):

```
if (0x11 <= loc <= 0x18)  return loc + 11;   // 0x1C..0x23
switch (loc) {
  case 0x19: return 0x1D;
  case 0x1A: return 0x20;
  case 0x1B: return 0x22;
  case 0x1C: case 0x1E: return 0x12;
  case 0x1D: case 0x22: return 0x15;
  case 0x1F: case 0x20: Mem[0x55B2]:wE484 = 1; return <stale>;  // NO value set!
  case 0x21: case 0x23: return 0x17;
}
```

Quirk: the `0x1F/0x20` branch writes `wE484 = 1` and falls through to `return`
without setting a value (uninitialized stack slot in Reko's rendering — the
asm just doesn't write one). Callers must not use the return on that path.

#### 7.15 Facing / Firing Arcs — NOT IMPLEMENTED in Combat

**File:** All combat source files (GeneratedCode10-19.cs)
**Status:** Confirmed absent — the game has **no facing direction or firing arc enforcement**

The game's combat system does **not** implement the tabletop BattleTech facing/arc rules at all. Here is the exhaustive evidence:

**1. The 9 body-part loop (`unknown_19EF_1886_1B776`) is NOT a weapon fire loop**

The function at `19EF:1886` (linear 0x1B776) iterates 9 SI/DI source-destination pairs, but each iteration calls `unknown_19EF_11BB_1B0AB` which is a **grid adjacency / critical transfer function**:

| Iteration | SI | DI | Label | What happens |
|-----------|-----|-----|-------|-------------|
| 1 | 0x564 | 0x324 | RA | 6×6 grid, reads `[SI]`, compares with `[SI±1]`, `[SI±8]`, writes bitmask to `[DI]` |
| 2 | 0x5A4 | 0x364 | RL | Same cellular-automaton adjacency check |
| 3 | 0x5E4 | 0x3A4 | RT | Same |
| 4 | 0x624 | 0x3E4 | HD | Same |
| 5 | 0x664 | 0x424 | CT | Same |
| 6 | 0x6A4 | 0x464 | LA | Same |
| 7 | 0x6E4 | 0x4A4 | LL | Same |
| 8 | 0x724 | 0x4E4 | LT | Same |
| 9 | 0x764 | 0x524 | CTR | Same |

Each call processes a **6×6 grid with stride 8**, performing 4-direction neighbor comparison, OR-ing bits (0x8/0x4/0x2/0x1) into `[DI]`. This is a cellular automaton that propagates critical hit damage between adjacent body-part slots. No weapon damage, to-hit rolls, or range checks exist in this function.

**2. No facing-direction variable exists per combat unit**

The only direction variable in the game is for **NPC world-map sprite rendering** ([`world-map.md`](world-map.md)) — `ES:[0xD398]`: high nibble indexes waypoint tables in `24C2` (M4.4a; old "BLD index" label not supported), low nibble direction/facing (0-7); arrival remaps `(old<<4)|lookup[old&7]`. This is never read during combat.

The unit status field at `0x406A` is purely a **dead/alive flag** (0 = inactive, non-zero = active). No direction bits are stored or checked anywhere in the combat code.

The death animation type at `ES:[0x37FE]` (values 1, 2, 8, 0xE, 0xF) controls **explosion visual type**, not facing direction.

**3. Targeting function has zero facing checks**

`ghidra_guess_1000_0934_10934` (the targeting/state check function) only checks:
- Unit coordinates (`ES:[SI+0x4004]`, `ES:[SI+0x4036]`)
- Weapon range from the definition record (`[BX+0x2EE7]` long, `[SI+0x2EE6]` short/medium bands)
- Weapon class (`[SI+0x2EE4]` bit 7 = personal weapon; low bits = cluster column)

**No call to any angle/direction function; no comparison of unit position vs target position for arc compliance.**

**4. The movement direction function is used only for pathfinding**

`unknown_19EF_0971_1A861` computes 8-direction vectors between source and destination. It is called in:
- `ghidra_guess_1000_160E_1160E` (LoS ray-cast) — for stepping tiles along the path
- Combat movement phase — for determining path, not for arc enforcement

The direction returned is used for tile stepping, NOT for checking whether a target is within a firing arc.

**5. Weapon iteration is per-slot, not per-arc**

Weapon definition records have stride 0x11 (17 bytes per weapon). The targeting function reads exactly ONE weapon record per invocation (the slot matching the target unit index). There is no iteration over all weapon mounts for a unit.

**6. AI target selection ignores facing**

`ghidra_guess_1000_0AB2_10AB2` selects targets purely from a story-state preference table (offsets 0x33-0x55, values 0x10-0x20 = target_slot+1). No angular or positional filtering.

**Conclusion:** The game's combat is a simplified 8-direction grid system where:
- Any weapon can fire at any target within range and LoS
- The 9 body-part pairs are for critical hit grid propagation, NOT weapon mount processing
- No torso twist / facing arc / rear arc rules exist
- Movement direction only affects pathfinding, not weapon availability

### 7.16 183B support family — actuator MP, prop resolver, placement (verified 2026-12-11)

**`183B:22BC` actuator damage → movement-MP reduction** (Reko `fn183B_22BC`,
verified body): base `t3770` = story `aC748[slot].b000D` (or `.b000E` when
`wArg06 == 0x02`); if neither actuator byte (`b0000`/`b0001`) has bit `0x08`
set → `t3770 = 1`; else halve `t3770` (+1 if `b000D` bit 0), then −1 per clear
bit among 4/2/1 of **each** actuator byte (floor 1 while `w377C` set); then
`t3770 -= [0x55EA][slot+110] / 5`, zeroed if that table byte minus… (`+110 ==
0x1E` forces 0). `t3770` is decremented per step by the mover, so this is a
**discrete MP cut from actuator/crit damage — heat-independent**. It does NOT
contradict §24.3 (heat's proven numeric effect stays the to-hit penalty); no
heat-pool input exists in this path.

**`183B:273D` prop-index → mech-record location resolver** (verified): index
`wArg06` through thresholds `0x3A/0x41/0x48/0x4F/0x51/0x53/0x55` → location
byte default `0x1C`, steps `0x1D`, `33`, `0x22`, `0x1E`, `0x23`, `0x20`,
`0x1F`; returns `aC79F[slot].b0000 == 200 ? 1 : mech_record[slot*0x7D +
location] + 0xC724` (story `+0x11..+0x23` aux band). Read-only probe helper
for the `fn0DAB_0002` ammo-prop pass; the `200`-test is an early-out whose
narrative meaning is open.

**`183B:2231` actuator bit-3 weapon-11 path** (verified shape, role inferred):
if both actuator bytes' bit 3 are set, a weapon-11 special path runs
(`fn1543_07CB(..., 0x20, 11)` + pushes); else the `0x3CE0` text path runs and
`[ds:22052].w00C8 = 0x04` is stored. Treat the "weapon-11" reading as inference.

**`183B:2835` unit-map placement scan** (verified shape): 3×3 walk
(`< 0x03` both axes, `di = base + row*3`), per cell `table [0x53D8]:0x0170[di*4]`
gated on `!= 0x90`, accepted cells call `fn0800_2DA8` (combat unit placement).

---

### 15. KNOWN GAPS (STILL UNVERIFIED)

1. ~~**Damage grouping:** How cluster weapons (LRM/SRM) distribute their multiple shots~~ **RESOLVED**: LRM/SRM fire as single aggregated salvo. 2D6 + cluster hits table at `DS:[0x566C]→0x2E5E` determines number of hits. Total damage = per_missile_damage (at 0x2EE3) × cluster_result, applied to ONE hit location. No per-missile distribution. See §6.6.
2. ~~**Ammo decrement instruction:** Where the ammo count is decremented~~ **RESOLVED**: The weapon definition table (`0x2ED8`, incl. `0x5652:0x2EE4`) is read-only (it holds class/cluster, not shots). Ammo decrement on the story slot mech struct (segment `0x3092`, stride 125, ammo at offset `+0x27`): players (combat units 0-3, story slots 0-3) at `0x2A02:C74B + unit_id*125 + stage_counter`, enemy mechs (combat units 12-15, story slots 4-7) at `0x2A02:C363 + unit_id*125 + stage_counter`. Player infantry (units 4-11) use a per-(slot,**skill-class**) burst counter at `0x2A02:C5D4 + slot*0x11 + skill` (`D360` = last-fired skill class, `D358` = consecutive count; the 4-check at `1000:479A` joins the same path either way — consumer unlocated) and decrement **no** ammo (`1000:47B9`–`4817` skip; §23.2/§23.4). See §6.5 Ammo Check.
3. ~~**Heat dissipation:** The heat sink logic between combat turns — how unit heat pool at `0x92`/`0x8A` decreases between rounds or after combat~~ **RESOLVED**: `ghidra_guess_1000_0673_10673` copies heat pool to penalty accumulator (0x6E) and clears pool to zero at end of each round. No gradual dissipation
4. ~~**Facing / firing arcs:** Whether torso twist restricts which weapons can fire~~ **RESOLVED**: **Not implemented.** The 9 body-part loop `unknown_19EF_1886_1B776` is a critical hit grid-adjacency propagator (cellular automaton on 6×6 grid with stride 8), NOT a weapon fire loop. No facing-direction variable exists for combat units. The targeting function `ghidra_guess_1000_0934_10934` checks only range, LoS, and ammo — no arc check. AI target selection is purely data-driven from story state preference table. Movement direction is only used for pathfinding tile-stepping. See §7.15.
5. ~~**Complete damage pipeline:** How to-hit, cluster hits, armor subtraction, damage overflow, and VGA effects chain together~~ **RESOLVED**: Full pipeline documented in §7. The to-hit check (2D6 vs TN at 0x4FC2), cluster table lookup (0x4F9F-0x4FC2), armor read (0x50F5-0x510E), damage subtraction (0x5133-0x5147), overkill/overflow (0x51C4-0x5250), slot advance via jump table (0x0B32), and VGA impact effect (0x18EF) are all mapped. Key discovery: damage overflow loops back to apply excess to the next body part via `ghidra_guess_1000_0B32_10B32`.
5. **Prone/knockdown:** Whether mechs can fall and how they recover
6. **No combat fog-of-war grid (corrected 2026-12-17).** `DS:[0x55D8]→0x40B4..0x42F3` is one **24-slot × 24-byte per-unit path-step array** (row stride 0x18, twelve signed `(dx,dy)` pairs per slot, `0x02` = empty sentinel; `41D4` is simply slots 12–23). `183B:000A` initializes all 576 bytes to `0x02`; `183B:193B` clears the slot's row and stores advances `[561C]:458E/[561E]:4590` from `1631:0006`; `183B:1774` replays the pairs from cell (26,12) drawing path glyphs via table `3B06[(dy+1)*4+(dx+1)]`; `1AE8:1037` consumes the pair indexed by `[562E]:slot+0x78` for movement animation; `1467:0D7E` zeroes all 576. It does **not** gate tile rendering or target acquisition. World map visibility is a separate bit-packed 128×128 grid (2048 bytes in save files). The `2A02:C724` reference is NOT fog — it's a per-story-slot data array (stride 0x7D) before `aC744[]`.
7. ~~**AI stage counter (`[BP-0x42]`):** How this increments through combat sub-phases~~ **RESOLVED**: Counter (0-11) selects n-th valid target from preference table at story state offsets 0x33-0x55. Stage 0xB = special end-of-round processing. 0xC = exit marker.

---

### 16. RNG IMPLEMENTATION

The game uses a single 3-byte rotate-through-carry RNG (loosely called an LFSR in older notes, but strictly it has no XOR feedback taps — the carry chains through rcl/rcr/cmc/sbb) with state at `segment:0x4FC0-4FC2`. Two code paths access it via different segments: `384B:4FC0` (19EF combat code) and `3EDB:4FC0` (207F world/BLD code), which may be aliased or mapped to the same physical memory.

**State:** 3 bytes at `[segment]:4FC0` (S0), `4FC1` (S1), `4FC2` (S2)

**Algorithm** (segment 19EF, linear 0x1AAB0, `unknown_19EF_0BC0_1AAB0`):

```
AL = S[0] >> 2                              // extract bits [7:2] from state byte 0
S[2] = RCL(S[2], 1)                         // rotate S2 left 1 through carry (carry = (S[0]>>2) & 2)
S[1] = RCL(S[1], 1)                         // rotate S1 left 1 through carry (carry = old S2 bit 7)
CMC                                         // complement carry
AL = SBB(AL, S[0])                          // AL = (S[0]>>2) - S[0] - borrow (from CMC)
AL >>= 1                                     // shift AL right 1
S[0] = RCR(S[0], 1)                         // rotate S0 right 1 through carry (carry = AL bit 0)
return S[0] XOR S[1]                        // output: XOR of state bytes 0 and 1
```

The segment 207F implementation (`fn207F_0BC0`) performs the same algorithm with the same 3-byte state at the same offset.

**2D6 Roll** (`ghidra_guess_0000_30F3_030F3` at segment 0000:30F3):
```
loop:
    RNG()                          → byte in AL
    AL &= 0x7                      → mask to 0-7
    if AL > 5: goto loop           → rejection sampling
    AL++                           → 1-6
    return AL
```
Called twice and summed for 2D6 range 2-12 (function at `ghidra_guess_0000_30DD_030DD`, segment 0000:30DD).


---

## 19. AMMO LIFECYCLE & ITEM-TO-UNIT BRIDGE

### Ammo offsets — code operands verified; struct layout audit still open

The code operands use `C74B` (= `0xC724 + 0x27`) for player ammo and `C78F` for max ammo,
and `C363` for the enemy-mech base. **Verified statically 2026-12-18 (v27):**
`1AE8:0239-0297` contains `add ax,0xC74B` (file `0x164CE`, bytes `05 4B C7`) and
`add ax,0xC363` (file `0x16500`, bytes `05 63 C3`), both after `imul slot,0x7D; add stage`.
Since `0xC363 = 0xC74B − 8·0x7D`, enemy slots 12-15 address
`0xC724 + (slot−8)·0x7D + 0x27 + stage` = story slots 4-7 at `+0x27+stage` — exactly the
ammo bytes in the enemy story records. The record-layout side remains unresolved: code
operands cover story offsets `+0x27..+0x32`, while the verified actuator bytes are
`+0x24..+0x27` and the crit band starts at `+0x33`; earlier docs also listed `+0x29/+0x6F`
or `+0x28/+0x7A`. **Treat the ammo struct-layout mapping as unverified** until a live
record dump closes it; the code offsets are what the binary instructions actually address.
Canonical layout table:
[`formats/memory-map.md`](formats/memory-map.md#mech-data-format-125-bytes-each-stride-07d).

### Two subsystems: equipment vs ammo

The game tracks items and ammo in **separate** subsystems:

- **Equipment / inventory** — `aD374[]` (quantity) / `aD376[]` (data), shop cases 0x06/0x07/0x08, and
  per-unit equip slots `C61D`/`C61E` (500 cr). This is **economy/inventory**, canonical in
  [`story/story-system.md`](story/story-system.md) §17.11 — *not* covered here.
- **Per-mech ammo bins** — below.

### Per-Mech Ammo Bins (code base `C74B + stage`, 10 stages)
- Tracks current ammo counts for up to 10 weapon systems per mech
- Initialized from mech templates
- Decremented by combat code
- Reloaded via fn11B8_194A (garage/repair screen)
- **0xFF sentinel** = energy weapon / infinite ammo (skip decrement in combat)

### Ammo Initialization Flow

```
EXE mech templates (125-byte structs embedded in binary)
  │
  ├─ fn0DAB_0D3D (0DAB:0D3D) — Random encounter enemy mechs
  │   Source: 3 far pointers at [0x5436]:0x2DF8 (LOCUST/WASP/STINGER)
  │   Target: C724 + slot*0x7D for slots 4-7 (enemy story slots)
  │   Selection: RNG % 3
  │
  ├─ fn11B8_104E (11B8:104E) — COMMANDO (case 0x1E dispatch)
  │   Source: [0x54D6]:0x467 (segment ptr + 1127)
  │   Target: C724 + first_free_slot*0x7D
  │
  ├─ fn1CD3_0004 case 0x01 (ENTER_BUILDING) — Big struct init
  │   Copies 0x3959 bytes from template segment to C724
  │   Sets up multiple story slots at once
  │
  ├─ fn1CD3_0004 case 0x23 (NEW_GAME_INIT) — Full game init
  │   Calls fn11B8_137F → fn11B8_1441 → fn0FDC_0629 → fn11B8_104E
  │   Sets up Chameleon via template copy
  │
  └─ 0x22 memset at 0000:747C-74BD — Default fill
      Writes 0x22 (34) to all struct bytes 0..0x54 for slots 0-3
      Overwritten by template copies above
```

### Ammo Decrement in Combat

Combat code at segment `0x2A02`:

```
Player mechs:  DEC byte ptr [0x2A02:C74B + unit*0x7D + stage_counter]
Enemy mechs:   DEC byte ptr [0x2A02:C363 + unit*0x7D + stage_counter]
Player infantry (slots 4-11): INC byte ptr [0x2A02:C5D4 + unit*0x11 + skill_class] (burst counter, capped 4)
```

- `stage_counter` = per-unit attack sub-phase `[BP-0x42]` (0..0xA at this site)
- The instruction adds `stage_counter` to `C74B`; which struct bytes that maps to is part of the
  open offset audit above (the old "ammo starts at +0x29" claim is not confirmed)
- `0xFF` sentinel check: if byte == 0xFF, skip decrement (energy/infinite ammo)
- Weapon class check: definition byte at `[SI+0x2EE4]` bit 7 = personal weapon; low bits = cluster column (the table does **not** store shot counts)

### Ammo Reload (Garage/Tech Screen)

Function at `fn11B8_194A` (`UNBTECH_11B8.c:1720-1835`):

```
For each weapon slot (0-9) where weapon type != invalid:
  1. Read current ammo:  es->C74B[slot + unit*0x7D]
  2. Read max ammo:      es->C78F[slot + unit*0x7D]
  3. If current == max:  skip (already full)
  4. Calculate capacity: max - current
  5. Get unit price:     table_0x2046[weapon_type] (or 2 for type 0x18)
  6. Prompt quantity via fn1543_0CDE()
  7. For each unit reloaded:
     a. Check tD370 >= unit_price
     b. INC byte at C74B[slot + unit*0x7D]
     c. tD370 -= unit_price
     d. fn1631_1FDF() redraw credits display
```

**Key observations:**
- Reload directly modifies per-unit ammo bins — no intermediate inventory
- Reload deducts directly from `tD370` credits — **never touches aD374**
- Price comes from weapon type lookup table, not from shop inventory

### Resolution: No Bridge Exists

**The `aD374` global inventory and per-unit mech ammo bins are entirely independent systems.**

| Operation | Affects aD374 | Affects C74B ammo | Affects tD370 |
|-----------|:---:|:---:|:---:|
| Shop: buy item (case 0x07) | +qty | — | −qty |
| Shop: sell item (case 0x08) | −qty | — | +qty |
| Equip slot 5/6 (case 0x0F/0x15) | — | — | −500 |
| Mech template init | — | writes initial | — |
| Combat firing | — | −1 per shot | — |
| Garage ammo reload | — | +1 per unit | −unit_price |

This means:
1. **Ammo** is tracked solely per-mech, initialized from templates, and reloaded by paying credits at the garage
2. **Equipment items** (weapons, armor, inventory objects) are tracked globally in aD374
3. **Equip slots** (C61D/C61E) are purchased upgrades (500 cr each) that enable unit capabilities

The original question ("how does aD374 connect to mech ammo bins?") was based on an incorrect assumption. There is no connection — ammo is managed entirely through the mech struct + credits, bypassing aD374 entirely.

---

## 20. ENCOUNTER SETUP & ENEMY GENERATION

> Moved from `world-map.md` §17.3–§17.6, §17.10 (2026-09-28): this is **combat setup**, not world-map
> behaviour. The world-map side — the encounter **trigger** (`RNG & bD330 == 0` plus the `bD310`/`bD346`
> mode guards) — stays in [`world-map.md`](world-map.md) §17.1–§17.2, §17.5.

### 20.1 Population (`fn0DAB_0D3D`, segment 0DAB:0D3D)

**File:** `UNBTECH.reko/UNBTECH_0DAB.c:972-1105`

When `fn183B_000A` is called, it invokes `fn0DAB_0D3D` to populate the enemy encounter group:

1. **Random position**: Units placed at (±10-17 from 26, ±10-17 from 12) on the 32×24 world map grid, independent of terrain type. Generated via `RNG & 0x07 + 0x0A`, with 50% sign negation.
2. **Clear all slots**: Slots 0-23 cleared (status=0, coords=0xFFFF) first
3. **Enemy infantry slots 8-15** (50% chance per slot):
   - Random equipment from table via 7-round loop: each round `RNG & 0x03` indexes 1 of 4 weapon types at `DS:[0x5434] + 0x2CF4` (weapon definition data, stride 0x11)
   - `bC61F[1][slot]` set to 0x08 (some type/weapon class)
   - `C618[slot][0..6]` each filled with `RNG & 0x03` (random item types 0-3)
   - HP/weapon state initialized via `fn0800_19DD` calls, combining 2D6 results
4. **Enemy mech story slots 4-7** (50% chance per slot; see corrected audit §20.3e):
   - Guard check at `C530[slot * 0x7D]` = party story slot `slot-4` byte0; skip if `0xFF`
   - Template selection: one raw `RNG % 3` indexes **3 static far pointers** at `[DS:0x5436]:0x2DF8` (`27E8:02F0/036D/03EA` = LOCUST/WASP/STINGER at runtime `2965` file `0x2B570/0x2B5ED/0x2B66A`)
   - Full 125-byte mech data copy from template to story slot; `D55E[8+slot]` = 0x00 if selector 0 else 0x92
5. **Placement** (records 8-15 then story 4-7): shared row-major terrain scan validates `prop = 1DE9:7AD[idx]` with `0x0F < prop < t0150` (`t0150=0x55`), writes slots 16..23 (infantry, 1 cell) then 12..15 (mechs, 2 cells); see §20.3e.

**IMPORTANT: No dynamic balancing** — There is NO code that reads the player's lance composition to calibrate enemy spawns. The 3 mech templates at `[DS:0x5436]:0x2DF8` are **static EXE data** (DS file `0x3CFA8`, 12 B far pointers; records file `0x2B570`, stride `0x7D`; not runtime-allocated from 1A00 — corrected 2026-12-19).

**Known mech definitions** (125-byte structs, stride 0x7D, mech ID at offset 0x7B):

| Mech ID | Name | Tonnage | Walk | Jump | Notes |
|---------|------|---------|------|------|-------|
| 0x00 | LOCUST | 20t | 8 | 0 | Fast scout |
| 0x01 | WASP | 20t | 6 | 6 | Jump-capable |
| 0x02 | STINGER | 20t | 6 | 6 | Jump-capable |
| 0x03 | COMMANDO | 25t | 6 | 0 | SRM-armed |
| 0x06 | URBANMECH | 30t | 2 | 2 | Slow heavy armor |
| 0x09 | JENNER | 35t | 7 | 5 | Story-only, Kuritan |
| 0xC8 | CHAMELEON | 50t | 6 | 6 | Player starting mech, story-only |

**Melee-only enemies:** The Spectator (decoy/non-combatant, mech ID 0x00 same as Locust) has a full
unit-type record in the binary (file `0x2B85E`: padded name + stats + bitmask, same shape as
LOCUST/WASP/STINGER/…) and a kill-noun `a spectator.` (file `0x3E070`, DS `0x3EC0`, same formatter
cluster as `Mech.`/`human.`). Spawner unisolated — OPEN (arena crowd? decoy?). Corrected 2026-10-13
(the old "not found in the EXE" claim was false).

**Known weapons** (17-byte stride, table at `DS:0x2ED8`): 33 weapons total, range includes: Cludgel, Knife, Sword, Vibroblade, Shortbow, Longbow, Crossbow, Pistol, Rifle, MachineGun, SRMissile, Inferno, LaserPistol, LaserRifle, Flamer, Small/Medium/Large Laser, PPC, AC/2/5/10/20, LRM5/10/15/20, SRM2/4/6, Kick.

**Key insight**: The encounter system generates up to 4 random mechs from a **fixed pool of 3 light mech templates** (likely Locust, Wasp, Stinger — the 20t lights), plus up to 8 random infantry. Heavier units like the Jenner (35t), UrbanMech (30t), and Chameleon (50t) are **story-controlled only** and never appear in random walking encounters. The game has zero assault or heavy mechs — the 50t Chameleon is the maximum weight. The player's perception of "not encountering heavy mechs when piloting lights" is a consequence of the fixed light-mech template pool, not any dynamic balancing algorithm.

### 20.2 `fn183B_28DB` — setup scan/path trace (corrected 2026-12-17)

`183B:28DB` is called from `183B:000A` (L0328) only when the active-unit scan found a unit; it is
not an encounter-position generator and does not use terrain. Verified body:

1. Saves cursor (`[55CC]:A44B`, `[55CE]:A44D`) into locals `[bp-12]`/`[bp-14]`.
2. Reads slot-4 X/Y (`0x2A0F:400C`/`403E`); if `[55D4]:C620 != 0x08`, instead reads X/Y of slot
   `C620` via `[55D2]:4004+slot*2` / `[55D6]:4036+slot*2`.
3. Centers the view: `0800:17BB(x,y)` → `207F:1314(cursorX,cursorY)` → `207F:1DF8`; stores the
   resulting cursor at `[5614]:E486`/`[5616]:E488`.
4. Scans slots `0x0C..0x17` for the first active unit (`[55E0]:406A != 0`) and records its X/Y
   in `[bp-0C]`/`[bp-0E]`; initialises step origin `(26,12)` and budget `[561A]:3770 = 0x1E`.
5. Loops up to 30 times calling `1631:0006(0x80, unitX, unitY, x, y, 0)`; adds returned
   advances `[561C]:458E`/`[561E]:4590` to `(bp-8,bp-0A)`, decrements the budget, and stops when
   the saved cursor matches the target coords (or the budget hits 0).
6. Restores the saved cursor via `2AA3(savedX, savedY)` (`17BB` → `1314`) and returns `[bp-2]`
   (**1 only when the in-loop path trace actually reaches the unit**; an immediate match at
   loop top returns **0** — M3.1 `5ff15cd` corrected the earlier "1 iff active extended unit"
   claim).

`183B:000A` then prints the encounter header/count strings directly (`1E56:03F5` at `ds:3402`,
`3414`, `341B`, `3421`, `3428`), asks messages/graphics options (`24F0`/`2556`), and enters the
combat loop. There is no BLD `0x33FC` script call in `000A`, and `w37FE=0x0F` there is the text
colour (not a count).

### 20.3 Initiation (`fn183B_000A`, segment `183B:000A`)

**File:** `UNBTECH.reko/UNBTECH_183B.c:7-303`

Called with `wArg04 = 0` when encounter triggers. Steps are listed in §20.3 below (updated
2026-12-17: path-step array, not fog; no w4FBC write).

1. **Lines 104-117**: Saves current unit state into encounter save buffers
2. **Lines 118-153**: Initializes combat arrays:
   - Clears position data (`0x4004`/`0x4036` = -1 for all 24 slots)
   - Sets all unit slots to inactive/dead (`w406A = 0`)
   - Initializes the 24-slot × 24-byte path-step array at `40B4..42F3` to `0x02` (empty sentinel), **not** a fog grid
3. **Lines 154-166**: Initializes unit flags and counters (8 iterations for various flag arrays)
4. **Lines 167-224**: Positions units based on current `A44B`/`A44D` coordinates, applying offset via `fn0800_191B`/`fn0800_186F`
5. **Lines 230-251**: Calls `fn0DAB_0D3D` for unit population, sets `w37FE = 0x0F` (**text colour**, not a count), counts active units in a separate local
6. **Lines 252-253**: Calls `fn183B_28DB` (scan active extended slots 12–23, run the 30-step path trace with `1631:0006`, restore cursor via `2AA3`; returns nonzero when an active extended unit exists)
7. **Lines 254-303**: Prints encounter strings directly via `1E56:03F5` (`ds:0x3402`, `0x3414`, `0x341B`, `0x3421`, `0x3428`…), displays enemy count UI, asks messages/graphics options (`24F0`/`2556`) and transitions into combat. No BLD script `0x33FC` reference exists in `183B:000A` (stale claim)
8. **Exit/post-combat**: ordinary victory/elude do **not** write `D330`; only the traitor
   cleanup path `183B:0CA1` (gated on `014A!=0 && D333!=0 && 374A!=0`) writes `D333=0`
   and `D330=0x7F` (see §20.3d).

### 20.3b Formation tables + L-AI-1 loop wiring (verified 2026-12-19)

- **Formation delta tables:** `DS:0x3A16/0x3A1E/0x3A26/0x3A2A` = file `0x3DBC6` in the frozen
  `UNBTECH.exe` (fixture `DS_3A16_formation_deltas`, 24 bytes, sha `11edf046…`): signed bytes
  `3A16` (8 entries) `[0,0,0,1,-1,1,-1,1]`, `3A1E` `[0,-1,1,0,0,-1,1,1]`, `3A26` (4) `[0,0,3,-3]`,
  `3A2A` `[-2,4,1,1]`. **Verified original mapping (audit 2026-12-19; `UNBTECH_183B.asm`
  185-274):** the 8-entry `3A16/3A1E` table applies to `C614` records 0..7 with `C620>=8`
  → combat slots 4..11 (`400C/403E/4072`), while the 4-entry `3A26/3A2A` table applies to
  story slots 0..3 → slots 0..3 (`4004/4036/406A`); each delta is applied to the saved cursor
  through `0800:191B` stepping and the cursor is restored via `0800:186F` per unit. Enemy
  slots 12..15 are written by spawner `0DAB:0D3D` (`4014/4046/407A`), not by these tables.
  **C L-AI-1 mismatch fixed in L-AI-2 (`558a5ad`):** `combat_stage_positions` now maps
  `3A26/2A` → story slots 0..3/units 0..3 and `3A16/1E` → C614 records 0..7 (`+0xC>=8`)
  → slots 4..11; enemy 12..15 default to the saved cursor (HARNESS) until C1 spawner.
  Formation-default v41 pin re-derived to story0 cursor+(0,-2)=0xC033, enemy12 cursor
  0xC035; explicit-position L-AI-1 pins unchanged. Position-array identities
  `0x55D2/55D6/55E0` remain OPEN.
- **C loop wiring (`42681e1`):** `LoopCombatPlan` default `LOOP_COMBAT_PLAN_SCRIPTED` (legacy
  staged orders/`battle_run_round` unchanged) vs `LOOP_COMBAT_PLAN_AI` (`battle_run_round_ai`
  + `battle_post_round_rout` under rounds<64 / `combat_active` / side-alive); staging APIs
  `loop_set_combat_plan`/`loop_combat_plan`, `loop_stage_combat_positions`,
  `loop_stage_combat_records`; audit `loop_combat_start/last/rounds/shots`; `phase_combat`
  syncs `b.credits = g.credits` before and `g.credits = b.credits` after `battle_wrap_up`
  (A7 scrap writes `b->credits`); `loop_run` runs combat before economy to match
  `0800:0287..02B5` → `183B:000A(0)` before `0800:02FE`. Remaining OPEN: C1b spawner
  integration/28DB (C1a library landed §20.3e), loop rout reachability without enemy
  infantry; L-AI-3b1/3b2 post-combat state subsets landed below (UI wiring open).
- **Selftest group `selftest_loop_combat_ai` (30 OK groups at L-AI-1; 32 after L-AI-2):** deterministic derived pins with
  explicit positions `0x0215/0xC035` vs `0x0215/0xC03B`, weak enemy armor/structure 1 +
  LargeLaser crit, record 1 Tech 5, seed `08 C6 1C`: 6 rounds / 6 shots / RNG `472F07` /
  credits 694; seed `09 C6 1C`: 5 rounds / 5 shots / RNG `D7E421` / credits 641; twin
  identical. The audit's unrecorded probe expectations (seed 8: 1 round/7 shots/`f88978`;
  seed 9: 2 rounds/9 shots/`fafa06`) did not reproduce with this staging and remain OPEN
  (not fitted).

### 20.3c Map/props staging (L-AI-2 audit + implementation 2026-12-19)

- **Original `183B:000A` normal (arg 0) encounter does not load a map segment:** the `1DE9`
  segment is already live from the world renderer/tile loader. `000A` copies the 3×3 block-code
  window `[55D0]:7A4..7AC` to the stack, clears `32AE[0..23]`/`3920`/`4004`/`4036`/etc., then
  places units; the spawner `0DAB:0D3D` calls `207F:1314(A44B,A44D)` + `207F:1DF8` before
  positioning enemies (`UNBTECH_0DAB.c:993-996`); `183B:28DB` also calls `17BB/1314/1DF8`
  (`UNBTECH_183B.asm:4554-4565`). Only arg==2 calls an extra `1314/18EF/0800:0E4B/1F3D:06C3`
  refresh (`183B.asm:517-530`). `3750` is not initialized by `000A`; it is written later by
  `0800:0E4B` (`battle_present_0e4b`).
- **Tile data source:** tracked `full_loop_game5_v1.json`/`ai_round_game5_v2.json` map segments
  have `segment[0x101D..0x141D] == MAP5.MTP[0x21D..0x61D]` (1024/1024 exact) and
  `segment[0x141D..0x201D] == MAP1.MTP[0x61D..0x121D]` (3072/3072 exact) — raw MTP tile bytes
  of the current 32×32 map with stale previous-map remainder, not decoded tile ids.
- **C gap:** `phase_combat` does not copy `g.cursor_x/y` into `b.cursor_x/y` and never stages
  `b.map`; `battle_init` leaves an open map (`len=0x800`, gate 1, props 0), so every `1BFE`
  is clear and every `193B` cost is 1. `BattleTileMap` holds `props/len/base/gate/raw/raw_len`
  and `battle_map_update_base` sets `base` only — **missing `[09EF]=xt` (col) and
  `[09F1]=yt*24` (row_off) fields** verified in `UNBTECH_207F.c:2631-2643`.
- **L-AI-2 implemented (`558a5ad`):** `BattleTileMap.col`/`row_off` added and
  `battle_map_update_base` now writes all three `207F:1DF8` words; `LoopCombatMap` +
  `loop_stage_combat_map` host-stage `segment[0x3000]`, `segment_len`, `window_len` (live
  0x800), `gate` (live replay `0x55`; provenance OPEN) copied into
  `b.map.raw/raw_len/props/len/gate` after story setup (base left 0); `phase_combat` copies
  cursor `g.cursor_x/y` → `b.cursor_x/y`; formation mapping fixed per §20.3b; enemy slots
  12..15 default cursor (HARNESS) until C1 spawner; no map keeps open-map default (raw_len 0,
  len 0x800, gate 1, props 0). New `selftest_loop_combat_map` (v42, group **32**): 1DF8
  vectors (`0x0215/0xC035` → base 0x64/col4/row_off0x60; `0x1A/0x0C` → 0xC7/7/0xC0),
  unstaged control preserving L-AI-1 pins (6/6/`472F07`/694, seed9 5/5/`D7E421`/641),
  synthetic blocked segment → 64 rounds/0 shots/RNG `08C61C`/500 cr twin, 1314 rebuild proof,
  formation checks, save-backed GAME5 staging (cursor 0x0215/0xC035, credits 57, story0
  0x43, unit0[0] 0). OPEN: gate provenance, C units 4..11 never alive from records (position
  mirror only), `0x55D2/55D6/55E0` identities, `3750` initial fidelity, L-AI-3a state tail
  landed, C1 spawner.

### 20.3d Post-combat flow audit (L-AI-3, read-only 2026-12-19)

- **Traitor cleanup only writes `D330=0x7F`:** `183B:08A0` gate `014A!=0 && D333!=0 &&
  374A!=0` → `0CA1`: `1F3D:086A`/`0259`, `C614[D331]=0xFF`, `4072[D331]=0`, `D333=0`
  (`0CD1` file `0x14481`), `D330=0x7F` (`0CD5` file `0x14485`, bytes `26 c6 06 30 d3 7f`);
  ordinary victory/elude do not write D330 (D330 writers exhaustive: `0800:4DC7` zero block,
  `11B8:0E24=0x1F` traitor recruit, `183B:0CD5=0x7F` traitor cleanup, BLD F4/SET, save load).
- **Finish conditions (`0EF6..0F4D`):** `[bp-12]=1` when arg1 && `406A[0]==0`; arg2 &&
  `[bp-0C]==0 && 406A[0]==0 && D32F==0`; `[bp-0C]!=0`; or **`[014A]==0`** (party wipe).
  Epilogue `1037..1081`: no battle → `140D`; else window 3; arena arg1..2 → `136D`;
  `[bp-6]==0`/`[bp-38]!=0`/`[014A]==0` → `12BF`; else victory `1081`.
- **Victory/wrap gating:** `1081` window1/frame1, prints `DS:0x38FC` if any `393C[12..23]`
  set; skip conditions all story0..3 FF or all `393C[12..15]==0`; `114A..1173` scans C614
  records 0..7 and calls `0DAB:0002` on **first** record with `byte0!=0xFF && byte+9(Tech)>0`.
  `04F9` wreck-grant gate `117C..124C` (markers `393C`/`3954`, record `+0C!=0 && C620>=8`,
  some story0..3==FF, 9-byte block window `[bp-1C..-14]&0x80==0`; `[55D0]` writer OPEN).
- **`183B:1251` tail:** calls `0DAB:094B` (pocket loot), then `D335=0` at `125A` (file
  `0x14A0A`); sums `10*C615 - C623` over occupied C614 records 0..7; if sum!=0 calls
  `1431:000A(0)` free heal at `12B4`; `12E2`: `014A==0` → `141A`; arg1..2 → `1300` return
  message (`DS:0x3954`, window4 + `0800:4CAC(1)`, `17BB`/`2835`/`1314`/`18EF`); elude `12BF`
  only if `014A!=0` prints `DS:0x3936`; `141A` restores `4024/4056` from `D390/D392`,
  `397C/396C=0xFF`, `40AA=0x10`.
- **`0DAB:094B` pocket loot (ASM 1085-1210; corrects earlier summaries):** gate scans slots
  4..11; if all `393C[slot]==0 && 393C[slot+12]==0` return (no draws/credits). Count
  `N = #slots 4..11 with 393C[slot+12] != 0` (`3954`). Draws exactly **N** raw RNG (`0` when
  `N==0`), each adding `(raw&0xF)+3`; floor `sum<2 -> sum=2` **is reachable at N==0**
  (0 draws, credits += 2; earlier read of a do-while always drawing was wrong). Cash is
  added to `D370:D372`. `C6EB` weapons-confiscated flag and swap subset landed in L-AI-3b2
  §20.3f: literal `C6EB+0x11*slot` = story[0][0x0B..0x71], story[1][0x05]; `C6A7/C61F`
  record +0xB; `0FDC:15E6` direct/chain semantics (see below).
- **Party death prompt/restart:** verified strings: `DS:0xF1` "Jason" file `0x3A2A1`,
  `DS:0xF7` "Rex" `0x3A2A7`, `DS:0xFB` " has died.  You cannot finish the game without
  him." `0x3A2AB`, `DS:0x12F` "Do you want to play again?" `0x3A2DF` (`0x3A2BB`/`0x3A2EE`
  are interior points, not starts). `0800:0496` gate `[014A]==0` or `[01A8]!=0`; death text
  only when `014A==0`; refs `0800:04BC/04C1/04C4/04E5`; Yes → `0800:4DC7` restart (zeroes
  `D30C..D36F` incl D330/D331/D332/D333/D335, ends `014A=1`); No → `[0152]=1` exit.
  `[014A]=0` writers: `1631:1A9F`, `1AE8:1BD7`, `1CD3:139A`; new-game `0800:5094` sets 1.
- **L-AI-3a implemented (`6f74ce4`):** `BattleOutcome.OUTCOME_PARTY_WIPE` (`combat_active==0`
  skips wrap-up/tail, latches `party_wipe`); `BattleState` fields `d330/d332/d335/w374a/
  party_wipe/heal_sum/heal_request/loot`; `battle_pocket_loot` (`0DAB:094B` gate over slots
  4..11, N=3954 count, exactly N raw RNG draws with `(raw&0xF)+3`, floor 2 reachable at N=0,
  credits += sum; `BATTLE_DRAW_POCKET_LOOT` ledger), `battle_heal_sum` (`10*C615-C623` over
  records 0..7), `battle_traitor_cleanup` (gate `014A && D333 && 374A`, C614[D331]=FF,
  4072[D331]=0, D333=0, D330=0x7F); loop `LoopCombatTraitor`/
  `loop_stage_combat_traitor`, `LoopCombatSetupCb`/`loop_stage_combat_setup_cb`,
  `BattleHealCb`/`loop_stage_combat_heal_cb`, `LoopCombatResult`/
  `loop_combat_result`, `loop_combat_story_out` (out-of-band; staged snapshot unchanged).
  `phase_combat` stages D330=rng_mask/D335=cooldown_a/traitor fields, runs traitor gate
  after each round before rout, then ELUDE/PARTY_WIPE/VICTORY; VICTORY runs wrap-up +
  loot + D335=0 + heal sum/callback; writes RNG/credits, D330 only if traitor cleanup
  changed it, D335 always; g.w014A untouched; latch cleared. New `selftest_loop_combat_post`
  group **35** (v43): A L-AI-1 pins unchanged 6/6/`472F07`/694 + D335 0x3F->0, B one marker
  1 draw/raw 253->+16->710, C two markers draws 253/237->+32->726, D `393C` only 0 draws +2
  ->696, E no markers 694, F elude no tail/D335 kept, G party wipe 1 round/D335 0x3F/no
  tail, H rout 3 rounds/3 rout draws/`C130E1`/credits500/D335 cleared, I traitor cleanup
  `D330 0xFB->0x7F`/`g.rng_mask` writeback + gate-off control, heal sum 15 -> callback
  level0, J story_out/result/twin. HARNESS: setup callback markers/infantry/owned status,
  heal callback (no BLD hospital cross-call), round-loop cap. OPEN: turn texts/presentation
  branches, C1b spawner integration/`28DB` (C1a landed `a12fb6d`), `[014A]` dual role,
  canonical story store. (L-AI-3b1 death/restart subset `41e85fc` and L-AI-3b2 salvage/swap
  subset `bbcb104` landed; see §20.3f below.)


### 20.3e C1 enemy spawner audit (`0DAB:0D3D`, read-only 2026-12-19)

**Entry/caller:** file `0x9BED` (len `0x725`, first 16 B `55 8b ec b8 36 00 9a dc 2f 7f 18 56 8e 06 2a 54`,
fixture anchor `SPAWNER_0DAB_0D3D`); only caller `183B:02E4`, normal encounter `[bp+6]==0`
only (arena args 1/2 skip it). No stack args; locals `0x36`; returns nothing.
**Static tables (corrected):** `[DS:0x5436]` is a relocated DGROUP pointer (`0x36DB` link →
`0x3858` runtime) never written after load; `[DS:0x2DF8]` file `0x3CFA8` 12 B = 3 far
pointers `27E8:02F0`, `27E8:036D`, `27E8:03EA` → runtime `2965` records at file
`0x2B570`/`0x2B5ED`/`0x2B66A` (LOCUST/WASP/STINGER, each 125 B, selector 0/1/2, mech ID
`+0x7B`=0/1/2, tonnage 20, FNV-1a32 `74BF06D6`/`1059981C`/`CAC424B6`). They are entries
0..2 of the contiguous 4-record mech-definition array (`0x2B570`…`0x2B6E7` COMMANDO;
fixture `MECH_TEMPLATES_27E8`); not runtime-allocated from 1A00. Equipment-index table
`DS:0x2CF4` file `0x3CEA4` 22 B (`0a 0c 09 07 00 08 01 03 05 07 07 08 06 04 03 02 00 00 08 09 0d 0b`;
fixture `DS_2CF4_equip_index`); gate `t0150=0x55` DS:0x0150 file `0x3A300` (fixture
`DS_0150_terrain_gate`); RNG image seed `04 03 02` DS:0x4FC0 file `0x3F170` (fixture
`RNG_SEED_4FC0`).

**Exact stage order / RNG draws:**
1. `207F:1314(A44B,A44D)` + `207F:1DF8` (0 draws).
2. Position: `dx=(RNG&7)+0xA`, `if (RNG&1) dx=-dx`; `dy=(RNG&7)+0xA`, `if (RNG&1) dy=-dy`
   (4 raw draws); origin `(26+dx, 12+dy)` stored in `bp-28/bp-2E/bp-30/bp-32`.
3. Clear combat slots 12..23 only: `406A=0`, `4036=0xFFFF`, `4004=0xFFFF`.
4. Unit records 8..15 (`C614+0x11*i`): clear byte0=`0xFF`; one gate draw (`RNG&1`); if set:
   byte0=1, `+0xC (C620)=8`; `wsum=Σ 7×(RNG&3)`; `+0xB (C61F)=DS:2CF4[wsum]`;
   `+1 C615=2D6(0800:19DD)`; `+0xF C623=(u8)(10*C615)`; `+2 C616=2D6`; `+4..+0xA C618[0..6]=RNG&3`
   (7 draws); `+0xD C621=RNG&3`; `+0xE C622=(u8)(2D6+2D6)`. `0800:19DD` is 2× `19F3`
   rejection `do ax=RNG while ((ax&7)>5); (ax&7)+1`.
5. Story slots 4..7 (`C724+0x7D*i`): clear byte0=`0xFF`; one gate draw; if set and
   `C530[0x7D*i]` (= party story slot `i-4` byte0) != `0xFF`: one selector draw `%3`, copy
   `0x7D` bytes from far `[DS:0x2DF8+4*sel]` into `C724+0x7D*i`, store
   `D566[i]=D55E[8+i]= (sel==0)?0:0x92`.
6. Infantry placement for records 8..15 (shared scan): index
   `idx=(sar(y,1))*0x18+sar(x-0xD,1)+[09ED]` (+1 if x even and A44B odd; +0x18 if y odd and
   A44D odd); window coords `col=sar(x-0xD,1)+[09EF]` (+parity), `row=sar(y,1)*0x18+[09F1]`
   (+0x18 parity); valid iff `0<=col<24 && 0<=row<0x240 && idx>=0 && 0x0F<prop<0x55` with
   `prop=1DE9:7AD[idx]`. X/Y packed transforms: `xw=(A44B+x)-0x1A`; if bit7 set:
   `x<0x1A ? xw&0x0F7F : xw+0x80`; `yw=(A44D+y)-0x0C`; if bit7 set: `y<0x0C ? yw&0xF07F : yw+0xF80`.
   Success writes `4014[slot]=X`, `4046[slot]=Y`, `40A2[rec]=0x10`, `406A[slot+8]=1`;
   failure X/Y=0xFFFF, `C614[rec] byte0=FF`, `406A[slot+8]=0`. Scan advances 1 cell; column
   counter resets at >0x10 (17 columns/row).
7. Mech placement for story 4..7: continues with an extra initial `x++/counter++` (11F5),
   scans with 17-column row wrap on failures and checks a second cell `idx±1` ((x^A44B)&1:
   odd → idx-1, even → idx+1), both passing. Success writes `4014[slot]=X`, `4046[slot]=Y`,
   `40A2[rec]=0`, `406A[slot]=1`; failure story byte0=FF, X/Y=FFFF, active=0. On success
   advance `x+=3, counter+=3`, reset counter=0/x=origin and y++ when counter>8 (9-col grid).
   Exact replicate must follow ASM `0DAB:0D3D` (especially the shared cursor and failure
   paths); original scan is unbounded — C needs a HARNESS candidate cap.

**Writes summary:** only `C614[8..15]`, `C724[4..7]`, `D55E[8..15]`, `406A/4004/4036[12..23]`,
`4014/4046[12..23]`, `40A2[8..15]` (**40A2 write-only:** exhaustive whole-EXE scan for byte pair `A2 40` finds exactly 4 hits, all writer stores at `0DAB:1925/2230`, `0FDC:2086`, `11B8:1818`; **no consumer exists in the shipped image** — M3.2b `3a23991`). It does **not** touch
`393C/3954`, `409A`, `32AE`, `3750`, `D330` or `374A`. `28DB` expects cursor, live 1DE9 map,
party story 0..3, record0 `+0xC` and active flags; it scans slots 12..23 and is behavior-
equivalent to the active-slot gate (path trace presentation OPEN).

**Deterministic pin (confirmed 2026-12-21 by C1a test and matched by an independent literal
ASM-state reference walk; NOT fitted):** seed `04 03 02`, cursor `0x0215/0xC035`, party story
0..3 occupied, synthetic property map all `0x20` → dx=-14, dy=+10, origin `(12,22)`,
`[09ED]=0x64`, `[09EF]=4`, `[09F1]=0x60`; infantry gates `176,40,245,126,40,187,182,203`
→ records 10,13,15 populated (C615 9/4/4, C623 90/40/40, C616 2/4/10, C621 0/1/2, C622
16/12/18); story gates `232,96,24,93` → only story 7 populated, selector 13 → WASP,
`D55E[15]=0x92`; **92 raw draws**, 6 rejection re-rolls, end RNG `[0xDB,0xD6,0x35]`;
all-passable placement active `{15,18,21,23}` with slot15 `(0x020B,0xC03F)`, slot18
`(0x0207,0xC03F)`, slot21 `(0x0208,0xC03F)`, slot23 `(0x0209,0xC03F)`. **Variation
correction (C1a test E):** emptying party story **3** skips the selector draw → **91
draws** (story slot 7's guard is `story[i-4]=story[3]`); emptying party story 0 still yields
92 draws because story 4's gate was even (earlier audit said party story 0 → 91, wrong).
All-blocked map → HARNESS cap, no active units, records marked 0xFF. Fixture anchors added:
`SPAWNER_0DAB_0D3D`, `MECH_TEMPLATES_27E8`, `DS_2DF8_enemy_template_ptrs`,
`DS_2CF4_equip_index`, `DS_0150_terrain_gate`, `RNG_SEED_4FC0` (`verify_fixture.py` OK).
**OPEN:** `40A2` consumer, `C620` band semantics, D55E semantics, pathological search
termination, sprite/ANM link, slots 4..11 alive/targeting model.

**C1a implemented (`5dc860b` cherry-pick `a12fb6d`, 2026-12-21, group 39):** new
`spawner.c/.h` + `battle.h/.c` story/40A2 mirrors + `main.c` + Makefile/CMakeLists. API
`int battle_spawn_enemies(BattleState*, u8 rng[3], BattleSpawnResult*)`; result fields
`draws`, `rejections`, `rng_end[3]`, `record_mask`, `story_mask`, `active_mask`, `x/y[24]`,
`selector[4]`, `cap_hit`, `candidates`; static `battle_spawn_templates[3][0x7D]`,
`battle_spawn_equip_index[22]`, `BATTLE_SPAWN_TERRAIN_GATE 0x55`,
`BATTLE_SPAWN_CANDIDATE_CAP 0x10000`. BattleState new `story[8][0x7D]` (battle_setup_story
fills) and `unit_40a2[16]`; placement mirrors `units[12..23]` (`x/y/alive/side/kind/d55e`).
Implements all 7 stages exact per ASM including shared 17-column infantry scan, mech 11F5
extra `x++/counter++`, 9-column `x+=3/counter+=3` advance, second-cell `(x ^ A44B)&1` check,
packed transforms, exact failures and party guard. Stage 0 note: calls 1314 when
`map.raw_len >= 0x9ED` (full-segment guard inside rebuild) + 1DF8 always. HARNESS: 0x10000
candidate cap with deterministic remaining failure writes; props-mirror fallback if no raw
segment. OPEN as above + 28DB path trace + C1b integration into 183B/loop (not wired).
New `selftest_combat_spawner` group **39** (39 OK data/no-data; 38 prior groups/26 BLD pins
unchanged): static table FNVs/EXE anchors, pin + independent reference walk, twin, 8
reference scenarios, blocked-map cap, gate boundary, second-cell perturbation, party-guard
variants (story3→91, story0→92). Gates clean make/CMake 0 warnings, 39 OK data/no-data,
ASan+UBSan clean, combat_diff 209/209, ai/full-loop strict/ledger/live_shots/fixture/
bld_tools green. C1b full spawner integration/`28DB` remains OPEN.

### 20.3f L-AI-3b post-combat audit (death/restart, `04F9` salvage, weapon swap, read-only 2026-12-19)

**Death prompt inline in `fn0800_0000` (`0800:0467..051B`, file `0x3896..`):**
- `0467`: if `[014A]!=0` render `1314/18EF/051B/06C3`.
- `0496`: if `[014A]==0 || [01A8]!=0`: call `1CD3:17C6`; if `[014A]==0`:
  if `C614[0]==0xFF` print `DS:0xF1` "Jason" else `DS:0xF7` "Rex"; print `DS:0xFB`
  " has died.  You cannot finish the game without him."; `1CD3:17EA`; `1F3D:0259`;
  `1E56:0388`. Then print `DS:0x12F` "Do you want to play again?"; call `0800:1A13(1)`;
  Yes → `0800:4DC7`; No → `[0152]=1`.
- `050D`: if `[0152]==0` continue main loop; else return from loop. `[0152]` only written
  0 at loop entry, 1 at 0507 (and one other BLD-force path). Strings verified at file
  `0x3A2A1/0x3A2A7/0x3A2AB/0x3A2DF`.

**`0800:4DC7` restart state (file `0x81C7`…; exact writes):**
`D452..D455=FF`; story slots 0..7 byte0 (`C724+0x7D*i`)=FF; unit records 1..7 byte0=FF;
`C618[0..5]=0`; `D30C[0..0x63]=0` (D30C..D36F incl D310/D330/D331/D332/D333/D335/D346);
`[53EA]:0x45DE[0..0x20]=0` (33 bytes); `C614[0]=0`; `C620[0]=8`; credits `D370=0x14`
(20), `D372=0`; holdings `D374/D378/D37C=0`; `D456=1`; `D138+i*0x10 |= 0x1F` for i=0..5;
`C615=8`; `C623=0x50`; `C616=9`; `C617=7`; `C61F=0`; `C624=0`; `C622=0`; `[0x4621]=0`;
`D562=0x96`; `D55E[0x10..0x17]=0xFE`; for i=0..3, k∈{0,0xC}: **one raw RNG draw**
(`207F:0BC0`); if draw&1 → `D55E[i+k]=0x92` (**exactly 8 draws**); `D33F=0x32`; `D340=0`;
`D450=D451=D557=0`; `D497/D4D7/D517[0..0x3F]=0`; slots 0..3 `40A6/409A=0`,
`3978/396C=0xFF`; slots 4..11 `40A6/409A=0x10`, `3978/396C=0xFF`; cursor
`A44B=0xC45`, `A44D=0xC019`; `[53D0]:0x64=0`, `[53D0]:0xFC=1`; `[53B0]:0x398E=0`;
`[53EC]:0x374A=0`; `[01A8]=0`; `[014A]=1`. `[0152]` is **not** touched. UI calls
`2FDC(6)`, `1FBE`, `4CAC(1)`, `0388`, `104E(0xCC)`, `1DA8`, `1314`, `18EF` are
presentation/HARNESS; the `2DA8(4,1)` MAP1 runtime tail (8 draws, [0150]=0x55, D346=0,
block ramp 1DE9:664 0x90..0xCF, stock rows, D398) and `051B` unit0 projection are
implemented in C (`loop_new_game_state`, slice 1A `2bb1041`). `2DA8` entry EXE file
`0x61A8`; `4DC7` `0x81C7`; `50C8` `0x84C8`; `051B` `0x391B`; `48B7` `0x7CB7`.

**`183B:117C..124C` `04F9` gate (file `0x1492C..`):** all four must hold:
(1) ∃i∈0..3 with `393C[i]!=0 || 3954[i]!=0` (word marker array `393C[0..15]`, `3954` is
marker word 12..15, `3954=393C+0x18`); (2) ∃i∈0..7 with `C614[0x11i]!=0xFF && C61C(+8)!=0
&& C620(+0xC)>=8`; (3) ∃i∈0..3 with `story[i][0]==0xFF`; (4) all 9 bytes of
`[55D0]:0x7A4..0x7AC` have bit7 clear (`<0x80`). `[55D0]` static image `0x1C6C` → runtime
`1DE9` via `+L`; writer of relocated value OPEN; bit7 meaning inferred (ordinary block codes
0x90-0x9F have bit7 set, so salvage is blocked on tracked GAME5 window). Preceding
`1081..1173`: prints defeat string if any `393C[12..23]` set; calls `0DAB:0002` on first
record with `C614!=FF && +9>0` when any story 0..3 FF and any `393C[12..15]` set.

**`0DAB:04F9` body (runtime `0728:04F9`, ASM `0DAB:04F9..0945`):** actor = record with
max `(s8)C61D[+9]` over records 0..7 with byte0!=FF, strict `>` starting from 0; for each
record i with `C614[i]!=FF && +8!=0 && +0xC>=8`: Yes/No `DS:0xFAE`; No → next record; Yes →
print actor name + `DS:0xFFF`, delay; attempt loop: **2 raw RNG draws** → marker
`k=(d1&3)+12*(d2&1)`; scan 16 word markers wrapping, first nonzero `393C[k]`, clear it,
count remaining; `src = k>=12 ? k-8 : k`; refusal if `(C799[src]==3 || C79A[src]==2 ||
C743[src]==0) && maxTech<4` (marker consumed, retry if markers remain; prints `DS:0x102F`);
grant: first story slot dst∈0..3 with byte0==FF; copy `story[dst][1..0x7C]` from
`story[src][1..0x7C]`; `story[dst][0]=323E[src]`; `C79D[dst]=i`; `C620[i]=dst`;
`D55E[dst]=(story[dst][0]==0x4C)?0:0x92`; `C79A[dst]=C799[dst]=1`; set `C743/C744[dst]=1`
if zero. Exactly 2 draws per marker attempt; no credits; UI/text is HARNESS. Note full
original story array extends beyond C's nominal 8 slots: `C530 = C724 - 4*0x7D`; `0DAB:055A`
src mapping may reference slots 0..11; C staging/owner decisions required.

**Weapon swap / `C6EB` (0x11-stride records, base C614):** `C61F = record0+0xB` (selected
weapon = `C614+0xB`); `C6A7 = record8+0xB` (`C614+0x93`), `C6A7[slot]` = records 8..15
weapon id; `C6EB = record12+0xB` (`C614+0xD7`); `395C = 393C+0x20` = marker words 16..23.
`0DAB:094B` sets weapons-confiscated flag when any slot 4..11 with `3954` marker nonzero
has `C6EB + 0x11*slot != 0` (bytes `26 80 BF EB C6 00 74 05` at file **0x9851**, not
0x9852). **Corrected literal walk (L-AI-3b2):** `C6EB+0x11*slot` for slot 4..11 adds
0x44..0xBB to `C614+0xD7`, giving `story[0]` offsets `0x0B,0x1C,0x2D,0x3E,0x4F,0x60,0x71`
then `story[1]+0x05` — **not** `story[slot-4]+0x0B`; GAME5 bytes `20 00 FF 22 22 02 FF 4E`
match this literal walk (pinned). Semantics OPEN. Swap path: if `C625 != 0xFF`
(`C625` = record1 byte0) call `0FDC:15E6(C6A7[slot])` for each `395C[slot]` marker; if
`C625 == 0xFF` interactive compare `C61F` vs `C6A7[slot]`, Yes → `C61F=C6A7[slot]`.
`0FDC:15E6` lists occupied records 0..7 (byte0!=0xFF); ≤1 occupied writes `C61F=arg`
directly; else menu swaps `record[unit][0xB]` with `arg`, sets `arg=old`, repeats while
arg!=0, duplicate message when old==new. **Correction:** the multi-unit 15E6 path does
**not** write C61F itself; C61F is updated only by the ≤1-occupied direct path (or stays
unchanged on cancel/chain end). `C6EB` text flag selects "weapons confiscated" string.
`C743/C744/C799/C79A/C79C` meanings remain OPEN.
**Turn texts/open:** traitor block `183B:08A0..0CDB` state writes (interrogation `08FF`,
links `09AD/0B40/0BD4`, cleanup `0CA1` implemented) and victory/elude presentation strings
verified but OPEN as a slice. Recommended slices: **L-AI-3b1** death prompt + `4DC7` restart
state/RNG subset with prompt callback (**landed `41e85fc`**); **L-AI-3b2** `04F9` salvage
grant + `094B` weapons flag/swap (**landed `bbcb104`**).

**L-AI-3b1 implemented (`78a8bd9` cherry-pick `41e85fc`, 2026-12-21, group 38):**
loop.c/.h/state.h/bld.h/main.c (+528/-8). APIs: `LoopDeathPromptCb` (HARNESS text/key UI;
`party_wipe`, name, user; nonzero=Yes); `LoopDeathPromptResult` `SKIP/CONTINUE/EXIT`;
`loop_death_prompt(GameState*, BldState*, cb, user)` implementing exact gate
`[014A]==0 || [01A8]!=0`, name `C614[0]==FF ? "Jason":"Rex"`, death/prompt flow, Yes ->
restart, No -> `w0152=1`, continue iff `w0152==0`; `loop_restart_new_game(GameState*,
BldState*)` implementing `0800:4DC7` vector + exactly 8 raw draws from shared roller
(`rng_draw_from(GameState*)` exposed; `rng_draw()` wraps `&g`). `[01A8]` identified as
existing `BldState.menu_sel[0x11]` (`BLD_MENU_SEL_01A8`); `D562=D55E+4` modeled as
`d55e[4]`; new `BldState` fields `d517[64]`, `d557`, `cache_45de[33]`, `d138[6]`,
`pos_396c/3978/409a/40a6[12]`, `ui_53d0_64/ui_53d0_fc/ui_53b0_398e/ui_53ec_374a`, and
`GameState.b4621`. Restart maps D452..455 to room.stored, story/units/state[0..0x63],
credits/holdings/cursor/thresholds, slot byte arrays, `[0152]` untouched. `loop_run`
deliberately unchanged (original inline block gate would change existing BLD/world pins);
callable API. HARNESS/OPEN: blocking text/key UI callback; presentation calls
`2FDC(6)/1FBE/4CAC(1)/0388/104E(0xCC)/2DA8(4,1)/1DA8/1314/18EF/051B/17C6/17EA`;
segment identity of GameState vs BldState mirrors; 12-slot decode of 24-slot mirrors;
roles of 45DE/D138/[53D0]/[53B0]/[53EC]/[4621]/D557 high byte; second `[0152]` writer.
New `selftest_loop_restart` group **38** (38 OK data/no-data; 37 prior groups/26 BLD pins
unchanged): gate truth table, Jason/Rex, Yes/No, NULL=Yes, full sentinel-filled restart
vector, 8 draws from actual roller/end state, explicit-GameState by-value isolation, twin
determinism, `[0152]` untouched. Gates: clean make 0 warnings/38 OK data+no-data/ASan+UBSan
clean/combat_diff 209/209/ai/full-loop strict/ledger/live_shots/fixture/bld_tools green.

**L-AI-3b2 implemented (`6aac865` cherry-pick `bbcb104`, 2026-12-22, group 40):**
battle.c/.h/main.c (+1498/-9). APIs: `battle_salvage_gate` (4-bit mask
`MARKERS/RECORD/STORY/WINDOW` = `183B:117C..124C` gate: 393C[i]||3954[i] i=0..3; record
0..7 byte0!=FF && +8!=0 && `(s8)+0xC>=8`; story0..3 byte0==FF; 9-byte block window
`[55D0]:0x7A4..0x7AC` bit7 clear from map raw or staged `block_window[9]`);
`battle_salvage_wrecks(BattleState*, u8 rng[3], BattleSalvageCb, void*, BattleSalvageResult*)`
exact `0DAB:04F9`: signed-max `(s8)(+9)` actor strict-`>` from 0; per qualified record
Yes/No callback, 2 raw draws/attempt `k=(d1&3)+12*(d2&1)`, 16-word marker wrap-scan/clear/
count, `src=k>=12?k-8:k`, refusal gate `(story[src][0x75]==3||[0x76]==2||[0x1F]==0) &&
maxTech<4`, grant dst=first story0..3 byte0==FF with copy 1..0x7C, byte0=`wreck_type[src]`,
`story[dst][0x79]=record i`, `infantry_records[i][0xC]=dst`,
`units[dst].d55e=(story[dst][0]==0x4C)?0:0x92`, `story[dst][0x76]=[0x75]=1`,
`[0x20]/[0x1F]` set to 1 if zero; no credits. `BattleSalvageResult` records gate/actor/
max tech/records/yes/attempts/draws/refusals/grants/no_destination/marker_cleared/guards/
grant_list/rng_end. `BattleLootResult` extended `weapons_flag` + `c6eb_bytes[8]` with cash
path unchanged; `battle_loot_apply_swaps` implements `094B` tail (`C625!=FF` →
`15E6`; `C625==FF` interactive compare); `battle_weapon_swap_15e6` implements occupied
list ≤1 direct write vs menu chain/duplicate/cancel; new `BATTLE_DRAW_SALVAGE` ledger site.
HARNESS: text/print/delay/menu callbacks; no-marker 16-word guard (original hangs, and
unreachable through gated entry); `story_hi[4][0x7D]` staging for story slots 8..11
(0xCB0C visibility identity OPEN). OPEN: `C743/C744/C799/C79A/C79D` meanings, `C6EB` flag
semantics, bit7 window meaning/writer, story slots 8..11 identity, menu geometry, C625/C620
aliases. New `selftest_battle_salvage` group **40** (v45; 40 OK data/no-data; 39 prior
groups/26 BLD pins unchanged): gate per-condition/combined/bit7/signed C620; actor
ties/negative/default/strict; No path no draws/writes; 2-draw marker formula/clear;
refusal retry/maxTech≥4/exit/C743; no-destination both branches; story_hi staging; twin
determinism/RNG end; bare 094B pins unchanged with flag off/on; literal C6EB walk; GAME5
vector; C625 both swap paths; 15E6 direct/chain/duplicate/cancel; independent literal
reference walk over all scenarios. **Segment-label correction:** savegame body's game-state
array is runtime segment `0x2A0F` (selector static `0x2892` in EXE DS pointer table + load
0x17D), not `0x3092` (a Reko pseudo-segment); `0x3092` remains a separate staging segment.
Gates clean make+CMake 0 warnings, 40 OK data/no-data, ASan/UBSan clean, combat_diff
209/209, ai/full-loop strict/ledger/live_shots(4 notes,7 controls)/fixture/bld_tools green.

### 20.4 Encounter flow summary (combat branch)

```
ENCOUNTER CHECK (0800:192-201 every frame)  ← world-map trigger, see world-map.md §17.1
  └─ True → fn183B_000A
      ├─ Save current positions
      ├─ Initialize combat arrays (clear all units)
      ├─ Populate enemies via fn0DAB_0D3D + fn183B_28DB
      ├─ Execute BLD script 0x33FC for encounter narration
      ├─ No D330 write on ordinary entry/victory (0xD330=0x7F is traitor cleanup only)
      └─ Transition to combat mode (same 104-px left panel / 216-px map layout; w4FBC not written here — see engine/viewport.md)
```


---

## 21. WEAPON SYSTEM (all combat — mech *and* infantry)

> Consolidated reference for the weapon system — shareable. Sources: canonical
> [`../combat-system.md`](../combat-system.md) (§6.5 ammo, §6.6 cluster, §13/§20 weapon data) and the
> decompilation ([`../../reko/gencode/`](../../reko/gencode/)). Verified items are marked ✅; uncertain
> items ⚠️. Last pass: 2026-09-28 (roadmap B2).

### 1. Multi-shot weapons (SRM / LRM) — "SRM 6 and the rest" ✅

Multi-missile launchers fire as a **single aggregated salvo** — there is **no per-missile hit-location
rolling**. Verified in the decompilation against `1000:4F92`:

```
per_missile_damage = weapon_record[weapon].byte[+0x0B]     # LRM=1, SRM=2
cluster_col        = weapon_record[weapon].byte[+0x0C]     # 1=non-cluster; SRM2/4/6 → 2/3/5; LRM5/10/15/20 → 4/6/7/8
if bit7(byte +0x0C) set      → skip cluster table                # personal/infantry weapon
if cluster_col <= 1          → single-shot path (no cluster table)

roll  = 2D6()                                  # 19DD die+die (rejection re-rolls advance state)
hits  = cluster_table[ roll*7 + cluster_col ]  # table via DS:[0x566C] + 0x2E5E, stride 7, rows 2..12, cols = flag 0..8
total_damage = per_missile_damage * hits       # applied to ONE hit location
```

- **Cluster hits table**: `DS:[0x566C] → 0x2E5E`, 7-byte stride per row (columns = flag 0-8), 11 rows (2D6 = 2..12). The **column is per-weapon** (see `[+0x0C]` above).
- So an **SRM-6** rolls 2D6, looks up its column, gets the number of the 6 missiles that hit, and applies
  `2 × hits` damage to a **single** location — not six separate locations. Same for LRM-5/10/15/20.

### 2. Weapon **definition** record (`DS:0x2ED8`, accessed via `DS:[0x5652]`, stride **0x11 / 17**) ✅

> **Corrected 2026-09-29 (WIP C5).** There is **no separate "instance" table**. `DS:[0x5652]` holds
> the data segment itself, so `0x2EE4` is simply record byte `+0x0C` of the same 33-record table at
> `0x2ED8`. The record is read-only during combat.

| Off | Abs | Meaning |
|-----|-----|---------|
| `+0x0B` | `0x2EE3` | **Damage** (per-missile for cluster: LRM=1, SRM=2) |
| `+0x0C` | `0x2EE4` | **Class/cluster**: bit7 = personal/infantry weapon, bits6-0 = cluster column (1 = single-shot) |
| `+0x0D` | `0x2EE5` | **Heat** (low nibble `& 0x0F`, added to the unit heat pool on fire, `1000:48E3`) + **minimum range** (high nibble) |
| `+0x0E` | `0x2EE6` | **Range bands**: bits7-5 = short, bits4-0 = medium |
| `+0x0F` | `0x2EE7` | **Long range** (byte) |
| `+0x10` | `0x2EE8` | **Skill class** (0 blades, 1 pistol, 2 rifle, 3 gunnery, 4 kick; indexed into the `C618` roster skills) |

Ammo is **not** in this table — it lives on the per-mech struct (combat-system.md §19). Energy weapons
never decrement ammo simply because they have no ammo bin (`0xFF` sentinel), not because of a flag here.

### 3. Weapon **definition** table (33 weapons, stride 17) — dumped from the binary

Located in `UNBTECH.exe` at file offset **`0x3D088`** (= runtime `DS:0x2ED8`; the name-printer pushes
`0x36DB:0x2ED8`), 33 records × 17 bytes, ending with `Kick`. Names are 10 bytes ASCIIZ (`+0x00`).
Field offsets are **✅ verified** (2026-09-29) — see §4. The trailing 7 bytes (`+0x0A..+0x10`) are
dumped verbatim below.

| # | Name | `+0A` | `+0B` | `+0C` | `+0D` | `+0E-0F` | `+10` |
|---|------|------|------|------|------|---------|------|
| 0 | Cudgel | 00 | 11 | 81 | 00 | 0221 | 00 |
| 1 | Knife | 00 | 10 | 81 | 00 | 0221 | 00 |
| 2 | Sword | 00 | 22 | 81 | 00 | 0221 | 00 |
| 3 | VibroBlade | 00 | 30 | 81 | 00 | 0221 | 00 |
| 4 | Shortbow | 00 | 11 | 81 | 00 | 0966 | 00 |
| 5 | Longbow | 00 | 13 | 81 | 00 | 0D87 | 00 |
| 6 | Crossbow | 00 | 23 | 81 | 00 | 0E88 | 00 |
| 7 | Pistol | 00 | 23 | 81 | 00 | 0965 | 01 |
| 8 | Rifle | 00 | 30 | 81 | 00 | 1FF0 | 02 |
| 9 | MachineGun | 00 | 30 | 84 | 00 | 0B88 | 02 |
| 10 | SR Missile | 00 | 02 | 01 | 00 | 28FF | 03 |
| 11 | Inferno | 00 | FF | 01 | 00 | 28FF | 03 |
| 12 | LaserPistl | 00 | 40 | 81 | 00 | 0D87 | 01 |
| 13 | LaserRifle | 00 | 42 | 81 | 00 | 2BF6 | 02 |
| 14 | Flamer | 00 | 20 | 81 | 00 | 0765 | 01 |
| 15 | SmallLaser | 00 | 03 | 01 | 01 | 0C43 | 03 |
| 16 | Med Laser | 00 | 05 | 01 | 03 | 1E87 | 03 |
| 17 | LargeLaser | 00 | 08 | 01 | 08 | 30CB | 03 |
| 18 | PPC | 00 | 0A | 01 | 3A | 39ED | 03 |
| 19 | AutoCann/2 | 00 | 02 | 01 | 41 | 4BF0 | 03 |
| 20 | AutoCann/5 | 00 | 05 | 01 | 31 | 39ED | 03 |
| 21 | AutoCann10 | 00 | 0A | 01 | 03 | 30CB | 03 |
| 22 | AutoCann20 | 00 | 14 | 01 | 07 | 1E87 | 03 |
| 23 | MachineGun | 00 | 02 | 01 | 00 | 0C43 | 03 |
| 24 | Flamer | 00 | 02 | 01 | 03 | 0C43 | 03 |
| 25 | LRMissile5 | 00 | 01 | 04 | 62 | 42EF | 03 |
| 26 | LRMissil10 | 00 | 01 | 06 | 64 | 42EF | 03 |
| 27 | LRMissil15 | 00 | 01 | 07 | 65 | 42EF | 03 |
| 28 | LRMissil20 | 00 | 01 | 08 | 66 | 42EF | 03 |
| 29 | SRMissile2 | 00 | 02 | 02 | 02 | 1E87 | 03 |
| 30 | SRMissile4 | 00 | 02 | 03 | 03 | 1E87 | 03 |
| 31 | SRMissile6 | 00 | 02 | 05 | 04 | 1E87 | 03 |
| 32 | Kick | 00 | 00 | 01 | 00 | 0221 | 04 |

### 4. Decoded stats (per field) ✅ — 2026-09-29

The same 33 records with the fields decoded. `heat`/`min` from `+0x0D` (low/high nibble); `S/M` =
short/medium bands from `+0x0E` (bits 7-5 / bits 4-0); `L` = long range `+0x0F`; `cls` = `+0x0C`
(★ = personal/infantry weapon, i.e. bit 7 set; the number is the cluster column).

| # | Name | dmg `+0B` | cls `+0C` | heat `+0Dlo` | min `+0Dhi` | S `+0E>>5` | M `+0E&1F` | L `+0F` | skill `+10` |
|---|------|-----------|-----------|--------------|-------------|------------|------------|---------|-------------|
| 0 | Cudgel | 17 | 81 ★1 | 0 | 0 | 1 | 1 | 2 | 0 blades |
| 1 | Knife | 16 | 81 ★1 | 0 | 0 | 1 | 1 | 2 | 0 |
| 2 | Sword | 34 | 81 ★1 | 0 | 0 | 1 | 1 | 2 | 0 |
| 3 | VibroBlade | 48 | 81 ★1 | 0 | 0 | 1 | 1 | 2 | 0 |
| 4 | Shortbow | 17 | 81 ★1 | 0 | 0 | 3 | 6 | 9 | 0 |
| 5 | Longbow | 19 | 81 ★1 | 0 | 0 | 4 | 7 | 13 | 0 |
| 6 | Crossbow | 35 | 81 ★1 | 0 | 0 | 4 | 8 | 14 | 0 |
| 7 | Pistol | 35 | 81 ★1 | 0 | 0 | 3 | 5 | 9 | 1 pistol |
| 8 | Rifle | 48 | 81 ★1 | 0 | 0 | 7 | 16 | 31 | 2 rifle |
| 9 | MachineGun | 48 | 84 ★4 | 0 | 0 | 4 | 8 | 11 | 2 |
| 10 | SR Missile | 2 | 1 | 0 | 0 | 7 | 31 | 40 | 3 gunnery |
| 11 | Inferno | 255 ⚠️ | 1 | 0 | 0 | 7 | 31 | 40 | 3 |
| 12 | LaserPistl | 64 | 81 ★1 | 0 | 0 | 4 | 7 | 13 | 1 |
| 13 | LaserRifle | 66 | 81 ★1 | 0 | 0 | 7 | 22 | 43 | 2 |
| 14 | Flamer | 32 | 81 ★1 | 0 | 0 | 3 | 5 | 7 | 1 |
| 15 | SmallLaser | 3 | 1 | 1 | 0 | 2 | 3 | 12 | 3 |
| 16 | Med Laser | 5 | 1 | 3 | 0 | 4 | 7 | 30 | 3 |
| 17 | LargeLaser | 8 | 1 | 8 | 0 | 6 | 11 | 48 | 3 |
| 18 | PPC | 10 | 1 | 10 | 3 | 7 | 13 | 57 | 3 |
| 19 | AutoCann/2 | 2 | 1 | 1 | 4 | 7 | 16 | 75 | 3 |
| 20 | AutoCann/5 | 5 | 1 | 1 | 3 | 7 | 13 | 57 | 3 |
| 21 | AutoCann10 | 10 | 1 | 3 | 0 | 6 | 11 | 48 | 3 |
| 22 | AutoCann20 | 20 | 1 | 7 | 0 | 4 | 7 | 30 | 3 |
| 23 | MachineGun | 2 | 1 | 0 | 0 | 2 | 3 | 12 | 3 |
| 24 | Flamer | 2 | 1 | 3 | 0 | 2 | 3 | 12 | 3 |
| 25 | LRMissile5 | 1 | 4 | 2 | 6 | 7 | 15 | 66 | 3 |
| 26 | LRMissil10 | 1 | 6 | 4 | 6 | 7 | 15 | 66 | 3 |
| 27 | LRMissil15 | 1 | 7 | 5 | 6 | 7 | 15 | 66 | 3 |
| 28 | LRMissil20 | 1 | 8 | 6 | 6 | 7 | 15 | 66 | 3 |
| 29 | SRMissile2 | 2 | 2 | 2 | 0 | 4 | 7 | 30 | 3 |
| 30 | SRMissile4 | 2 | 3 | 3 | 0 | 4 | 7 | 30 | 3 |
| 31 | SRMissile6 | 2 | 5 | 4 | 0 | 4 | 7 | 30 | 3 |
| 32 | Kick | 0 ⚠️ | 1 | 0 | 0 | 1 | 1 | 2 | 4 kick |

**Verification against tabletop stats:**
- **`+0x0B` = damage** — SmallLaser 3, Med 5, Large 8, PPC 10, AC/20 20; LRM 1 / SRM 2 per missile. ✅
- **`+0x0C`** — bit7 splits **personal weapons** (0-9, 12-14, all skill 0/1/2) from **mech weapons**
  (skill 3/4); bits6-0 are the cluster column (SRM2/4/6 → 2/3/5, LRM5/10/15/20 → 4/6/7/8). ✅
  MachineGun's `0x84` low nibble 4 = its **4-round infantry burst**. ✅
- **`+0x0D` low nibble = heat** — SmallLaser 1, Med 3, Large 8, PPC `0x3A&0xF`=10, AC/2 1, AC/10 3,
  AC/20 7, LRM5 2 … LRM20 6, SRM2-6 2/3/4 — all match tabletop. **high nibble = minimum range** —
  PPC 3, AC/5 3, AC/2 4, LRM 6, everything else 0 — matches tabletop minimums. (The game does not
  appear to apply a min-range penalty: no traced code reads the high nibble.)
- **`+0x0E` = packed range bands** — bits 7-5 = short, bits 4-0 = medium. Checked against the
  classifier: Med Laser S/M/L = 4/7/30 vs tabletop 3/6/9; PPC 7/13/57 vs 6/12/18; LRM 7/15/66 vs
  7/14/21; AC/2 7(sat)/16/75 vs 8/16/24. The classifier multiplies short/medium by 3 to match the
  distance metric (long `+0x0F` is already in that metric).
- **`+0x0F` = long/maximum range** (byte) — the range check compares it directly against the
  computed distance (`1000:09F5`).
- **`+0x10` = skill class** — 0 blades, 1 pistol, 2 rifle, 3 gunnery, 4 kick; used to index the
  pilot's skill in the `C618` roster array (`1000:4CA7`).
- **`+0x0A` is always `00` and never read** — reserved/padding.

**Reader:** the range-band classifier `ghidra_guess_1000_0934_10934` (`1000:0934`) reads `+0x0E`,
`+0x0F`; the fire code (`1000:4F79`…) reads `+0x0B`, `+0x0C`; heat (`1000:48E3`) reads `+0x0D & 0x0F`;
skill (`1000:4CA7`) reads `+0x10`. The two sentinels are runtime-substituted (both **C10 ✅**):
`Kick`'s static `dmg=0` is overwritten at `1000:4F55` with **tonnage ÷ 5** (`ES:[0x3103]` = Kick record
`+0x0B`), and `Inferno`'s `dmg=0xFF` is forced to **0** while it arms the target's heat-surge counter
(`1000:50E7`) — see §27.1/§27.2.

### 5. Cross-references

- Ammo model, heat generation, damage pipeline: [`../combat-system.md`](../combat-system.md) §6, §7, §19.
- Weapon combat data / templates: §13, §20.
- Cluster/hit-location tables: `[0x566C]:0x2E5E` (cluster), `[0x566A]:0x2E43` (hit location).

### 6. Used vs unused — the table is complete, the game uses a subset ✅ (2026-11-04)

The 33-record table covers the **full 3025 tabletop mech arsenal** (Small/Med/Large Laser, PPC,
AC/2/5/10/20, LRM5/10/15/20, SRM2/4/6, MG, Flamer — stats verified tabletop-accurate above) plus
15 personal weapons and Kick. **Mech armament entries are weapon-index+1** (`0x10–0x20` = weapons
15–31, filtered `&0x7F` in the picker `1000:0AB2`; `0x22` = inert filler, bit7 = skip at the
`TEST [BP-0x48],0x80` gate). Armament bytes (`+0x33..0x55`) swept across **all** saves
(`game/GAME1-6`, `original/saves/GAME1-6` + `GAME1_ghidramcp`):

- **Mounted somewhere:** SmallLaser (15), Med Laser (16), LargeLaser (17, Chameleon only),
  mech MachineGun (23), SRM2 (29, Wasp only), SRM4 (30), SRM6 (31, Commando only).
  **Text-index skew:** weapon text index is stats idx−1 for 0x1C→0x1D (SRMissile2; stats record 0x1C is LRM20 dmg1 flags08); the `combat.c` `combat_text_to_stats[0x1C]==0x1C` comment/pin was stale 2026-12-11 text superseded 2026-12-12; fixed `2a577ca` (0x1C→0x1D + full 33-entry skew pin).
- **Never mounted in any save:** PPC (18), AutoCann/2 (19), AutoCann/5 (20), AutoCann/10 (21),
  AutoCann/20 (22), mech Flamer (24), LRM5/10/15/20 (25–28) — **10 of 17 mech weapons are dead
  data in practice**. No shop path sells mech weapons (`WEAPON.BLD` sells personal 0–11;
  LaserRifle (13) is a `WEAPON2.BLD` robbery reward; enemies roll 2–12 via `19DD`), and loadouts
  only change via story events (e.g. Stinger refit in `STORY_TEXT.txt:1093`), so these records
  can never enter play. The one partial exception is unconfirmed: the walkthrough notes an
  obtainable UrbanMech (`walkthrough/bt-walkthrough-1.md:221`) — no save contains one, so even
  AC/10 use is unverified.

---

## 22. ENCOUNTER FLOW (runtime-observed)

> Observed live on 2026-09-28 while playing a **late-game save** (slot 5: party
> Jason/Rex/Russ). Complements [`../combat-system.md`](../combat-system.md) (the RE spec) with
> the actual on-screen flow and the commands needed to drive it. Combat state lives in the
> **game-state segment `0x2A0F`** (see `../UNVERIFIED_DISCOVERIES.md` §6).

### Trigger
A **random encounter** while **walking** on the map (the party's mechs are the red sprites you move).
No encounter in the starting/degraded state (state array unset); it fires normally with a **progressed
save** (e.g. load slot 5 → you are placed on the map with your party — *not* in combat — then walk
until `Attacking force: …` appears).

### Setup prompts (in the left panel)
1. `Attacking force: <N>.` / `Engage in combat?  Yes No`  (Yes highlighted)
   - **No** = avoid → back to the map.
2. `Do you want the computer to fight for you?  Yes No`  (No highlighted = manual)
   - **Yes = auto-pilot** (live 2026-10-14): no command menu; rounds advance on a timer
     (~10–15 s per beat, `C8 §3.3` path). Verbose overlays that park the loop
     (rout/victory/salvage boxes) need one **Space** ack each; everything else runs hands-off.
3. `Combat messages:  None  Brief  Verbose`
4. `See combat graphics:  Yes No`

Observed attacking forces: `4 humans.`, `1 Mech and 6 humans.`, `2 Mechs and 6 humans.`
(live 2026-10-14: slot-5 training-field save, walked ~5 tiles south of load point —
units 2→10: party slots 0–1 + enemies 12,13 (mechs) + 16,17,19,21,22,23 (infantry)).

### Tactical combat
- **Left panel**: unit title `<Pilot>'s <MECH>` (e.g. `Jason's CHAMELEON`) over a command menu:
  `Walk / Run / Jump / Use Weapons / Kick / Computer / Scan Unit / Next Unit / Flee / Begin Fight`.
- **Map region (right 216 px, cols 13..39)**: fixed 13-row × (13 tiles + half-width side byte) composer (`18EF`/`06C3`, 8-px partial rows by Y parity); cursor/unit
  markers are placed relative to the centre cell (26,12) via `0800:0E4B`. There is **no** visible
  12×24 tactical grid; the old "12×24" was the per-slot path array size (`40B4`: 24 bytes/slot).
  `183B:1774` fills/inverts a 3×3-cell block for mech slots 0–3/12–15 (width 3 at x=25,
  y=10..12) and a 1-cell block for other slots (x=26, y=12) via `207F:2B87` (colour 0x0F;
  `2B87` is the cell-coordinate write-mode-2 block-fill/invert primitive with GC3=18h); the
  active cursor block uses colour 0x0E.
- **Begin Fight** executes the round: combat messages appear in the left panel, e.g.
  - `An enemy Mech uses a Med Laser on Jason's Mech. Missed!`
  - `An enemy Mech uses a MachineGun on Jason's Mech. Hit Center Torso.` (hit/damage lines are magenta)
- **Kick target selection** (physical attack): header `Choose the enemy to kick:`, `Target: <MECH>`,
  `Range: IN/OUT`; options `Target here / Next enemy / Cancel`.
- **Flee** (menu option): → `You have eluded your enemies! Press a key.` → returns to the world map.
  Failed pre-combat evade → `You did not evade them!` → forced setup → battle.
  Failed in-battle Flee → `You do not escape! The enemies engage in combat.`
  (live 2026-12-15: 0/3 then success on a later round — keep ordering Flee;
  each failure costs a full enemy-action round, Verbose shows every shot).
- **Post-battle return restores positions**: `You return to where you were
  before combat took place.` resets cursor AND the `0x4004`/`0x4036` unit
  arrays — staged/teleported coordinates are wiped (live 2026-12-15: party
  back at GAME5 originals). Stage AFTER the last battle, never before.

### Combat-roster slots vs allegiance (t00 — CLOSED live 2026-12-15)
City-map battle transcript: `An enemy Mech uses a SRMissile2 on Rex's Mech.
Hit Right Leg.` — the attacker carries the `An enemy` article on the exact
dr2-pattern shot (`An enemy Mech uses a MachineGun…`, attacker `[BP-0x28]` =
slot 0). So combat-roster slot 0 is NOT story slot 0 (Jason — ours read
`<Pilot>'s <Mech>`): the C7 `0-3 = P-mech` labels describe DG routing/recompute
entry, not allegiance; story slots ≠ combat slots 1:1. Naming rule, both
directions observed live: enemies get the article (`An enemy human uses a
Rifle on Rex's Mech.`), ours get the owner (`Jason's Mech uses a
MachineGun on an enemy Mech. Hit Center Torso.`).

### Auto-pilot battle transcript (live 2026-10-14, Verbose + graphics Yes, vs `2 Mechs and 6 humans.`)
- `An enemy human uses a Rifle on Jason's Mech.` (infantry shoot at mechs — C7)
- `Jason's Mech uses a SmallLaser on an enemy Mech. Hit Left Torso.` (+ red beam VFX;
  hit/damage lines magenta, `Hit <Location>` naming incl. `Left Leg`/`Right Torso`/`Center Torso`)
- `Jason's Mech uses a MachineGun on an enemy Mech. Hit Center Torso.`
  → overlay `Some of the enemy humans have fled!` (rout wave 1)
- Firing ANM plays in the **left panel** (blue/white mech firing frame — O16 post-fire clip, C11b)
  with impact starburst on the target tile
- `An enemy Mech uses a Med Laser on Jason's Mech. Hit Right Torso.`
  → overlay `Some of the enemy humans have fled!` (rout wave 2)
- `Jason's Mech uses a Med Laser on an enemy Mech. Hit Left Leg. Critical!`
- `Jason's Mech kicks an enemy Mech. Hit Right Leg. Critical! Critical! Critical!`
  `Mech is destroyed!` (green — C10 kick kill; wreck debris sprite persists on the map tile)
  → overlay `The enemy humans have fled!` (final wave — all remaining infantry)
- Victory: `After an invigorating scuffle, you defeated the Kuritans. Press a key.`
- Salvage: `Jason uses his tech training to scavenge armor from the enemy Mechs.`
  (actor named = Jason ⇒ the max-C61D/tech unit; **+0 credits** this battle — no pockets gain,
  no wreck-grant Y/N fired)
- `You return to where you were before combat took place.` → world map, party intact
  (Jason/Rex/Russ bars full green), 57 C-Bills unchanged.

### Combat data (verified live)
This file records the **observation**; the address spec is canonical in
[`../combat-system.md`](../combat-system.md) §13 and [`../formats/memory-map.md`](../formats/memory-map.md) §3.

Observed live in segment `0x2A0F`: unit arrays `0x4004` (X) / `0x4036` (Y) / `0x406A` (status), 24 slots;
per-unit path-step rows at `0x40B4` (24 slots × 24 bytes, row stride 0x18, init `0x02` =
empty sentinel; `0x41D4` is simply slots 12–23; **not** a fog grid).
`bt_read_combat_units` / `bt_read_combat_grids` return this.

### Driving it (playtest notes)
- The encounter fires while pressing movement keys (`w`/`x` reliably) on the world map.
- The setup prompts and the command menu respond to **Space** (confirm) + **Up/Down** (navigate).
- Menu highlight can be position-sensitive; re-sample the screen between steps.

### dr2 full-reconstruction dossier (2026-12-15 — trip↔armor evidenced; transcript mostly absent)
dr2 (GAME5 load, slots buffed 0-2 → `0x14`, computer-fights Jason+Rex, Russ benched, rng
`08c61c`, battle to victory, 406 draws): 14 `CPU_EXECUTION_ADDRESS` trips, all site
`0971-091D`, + roster snapshots `trace_dr2_{pre,mid,post}.json` (rng `08c61c` → `6cd128` →
`d14103`) + trip screenshots `dr2_t00-t13` (`/mnt/data/opencode/`).
| # | slot | weapon | TN | best-effort attribution |
|---|------|--------|----|--------------------------|
| 0 | 0 | 0x17 MG-mech | 9 | t00 prologue `An enemy Mech uses a MachineGun on…` (target cut off). Roster t00 CLOSED by this line shape (see §22 roster note). |
| 1 | 0 | 0x06 Crossbow | 8 | 0x81-flag silent exit (Rifle/Crossbow class): no-result line expected. |
| 2,5,11,13 | 12 | 0x0F SmallLaser | 7/6/7/8 | flag `0x01` single-shots, dmg 3. |
| 3,10 | 12 | 0x10 Med Laser | 4/7 | dmg 5. |
| 4 | 0 | 0x17 MG-mech | 7 | dmg 2. |
| 6 | 12 | 0x1E SRMissile4 | 3 | cluster col 3, dmg 2/missile. |
| 7 | 0 | 0x10 Med Laser | 6 | — |
| 8 | 12 | 0x11 LargeLaser | 6 | dmg 8. |
| 9 | 12 | 0x1F SRMissile6 | 3 | cluster col 5, dmg 2/missile. |
| 12 | 0 | 0x20 Kick | 9 | TN read at 0971 is PRE-override (kick override forces TN=3 downstream at `1000:4822`), so 9 stands as observed. |
Armor deltas (11-location arrays, pre/mid/post snapshots, rng `08c61c` → `6cd128` → `d14103`):
pre→mid — slot0 idx6 20→18 (exactly one MG-mech dmg-2 hit landed on Jason pre-mid;
consistent with trip 0 or 4, both slot-0 MG-mech; timing vs the mid snapshot unlogged);
slot4 LOCUST idx0/1/3/5/6 [-2,-8,-8,-4,-8] (computer-fired player damage).
Mid→post — player slots return to template (buff removal + wrap-up repair, NOT new
damage: slot0 20s→template, slot1 likewise); enemy slots are REPOPULATED, not cleared
(post slot4 = pristine STINGER template) — do not attribute post-battle enemy armor.
Which exact trip caused the slot0 hit is unattributable (no per-trip rolls or text
beyond t00).
NOT recoverable from these artifacts: per-shot 2D6 rolls, hit/miss per trip (except via armor where unique), hit locations on misses, exact RNG states per trip (WP captured registers only). The trip screenshots catch pre-text states (panels empty except t00) — no transcript log exists.
Gap ledger for a live re-run (recipe): (1) at each `0971` WP trip, ALSO snapshot `0x3858:0x4FC0` (3B RNG) + full slot armors — gives rng_before/after per shot; (2) run the battle in text mode (graphics No, Verbose) and log every panel line — full transcript; (3) map the encounter spawner first (C1: templates, slot picks, ~84-draw fresh-spawn burst per dr3 model). With (1)+(2), every trip becomes a dr1-V1-grade corpus record.
Companion: dr2b (smaller battle, same rig) yielded 3 paired-site corpus records (`dr2b_s1/s2/s3_*` in `tools/playtest/corpus/shots-v1.json`, 87/87 green): each shot has BOTH the 0976 hitloc trip (AX roll + row) and the 0A47 to-hit trip (AX roll + story loc) — proving hitloc is computed before and independent of the to-hit outcome (misses still record 0x16/0x13), and that story loc needs roll+row (row 3 → 0x11 on a hit, 0x13 on a miss).

### dr5 full reconstruction (2026-12-15 — CLOSED: 25 shots, 20 corpus records, zero D-check failures)
Fresh auto-pilot battle (GAME5 city map, `2 Mechs + humans` encounter): 51 trips
(25× `0971` + 26× `0A47` incl. init trip a00), per-trip regs/stack/RNG/armor +
1bpp screenshots (`/mnt/data/opencode/dr5/`). Pairing `shot N = (qN hitloc-site,
aN+1 tohit-site)` + a00 init trip, verified 5 ways: weapon constancy qN==aN+1
(`[BP-72]`, 52/52 incl. stack), SI=attacker×0x7D at q (`0/1/12/13` =
Jason/Rex/enemy mechs), RNG always draws q→a / damage only in a→q, prologue
weapon matches, hit ⟺ roll ≥ TN holds 25/25 with machine TN. TN = `[BP-0x30]`
(machine `cmp ax,[bp-0x30]` at image `0x138C7`; the old `[BP-0x16]` guess is
wrong). New machine facts: `0971` = `lcall 0:0x19DD` hitloc roller + table
lookup (disasm image `0x137F1`); `0A47` = tohit compare + `Missed!`/`Hit!`
branches (image `0x138C7`); prologue text renders in fragments (weapon name
visible in 1bpp; full lines need color capture); struct array has independent
indexing (armor-loc ≠ struct-loc in general — open micro-item, filed).
| # | att | weapon | TN | roll | hit → damage |
|---|-----|--------|----|------|---------------|
| 0 | Rex | ML | 2 | 8 | slot5 idx8 −2 + struct −3 (=5) |
| 1 | enemy-12 | MG | 3 | 8 | slot1 idx1 −2 (Rex) |
| 2 | Jason | SL | 7 | 9 | slot5 idx4 −1 + struct −2 (=3) |
| 3 | Rex | SRM4 | 2 | 8 | slot5 idx7 −5 + struct idx7 −1 (=6 = 3×2) |
| 4 | enemy-12 | MG | 5 | 9 | slot1 idx6 −2 (Rex) |
| 5 | enemy-13 | ML | 3 | 9 | slot1 idx5 −5 (Rex) |
| 6 | Jason | SL | 5 | 6 | slot5 idx0 −3 |
| 7 | Rex | SRM6 | 2 | 8 | slot5 idx6 −3 + struct idx7 −3 (=6 = 3×2) |
| 8 | enemy-12 | ML | 6 | 6 | slot1 idx6 −4 + struct idx6 −1 (Rex) |
| 9 | enemy-13 | MG | 4 | 6 | slot1 idx5 −1 + struct idx5 −1 (Rex) |
| 10 | Jason | LL | 3 | 5 | slot5 idx9 −4 + struct idx4 −4 (=8) |
| 11 | enemy-12 | MG | 6 | 4 | MISS (clean — the corpus negative) |
| 12 | Jason | ML | 3 | 8 | struct-only idx4 −2 (armor already 0) |
| 13 | Jason | ML | 3 | 4 | slot4 idx0 −4 + struct idx0 −1 |
| 14 | Rex | ML | 1 | 6 | slot4 idx4 −5 |
| 15 | enemy-12 | MG | 3 | 6 | struct-only idx6 −2 (armor already 0) |
| 16 | Jason | SL | 3 | 9 | slot4 idx7 −3 |
| 17 | Rex | SRM4 | 1 | 10 | slot4 idx4 −1 + struct idx4 −5 (=6 = 3×2) |
| 18 | enemy-12 | ML | 3 | 10 | struct-only idx5 −3 + idx6 −2 (armor already 0) |
| 19 | Jason | SL | 3 | 10 | slot4 idx6 −3 |
| 20 | Rex | SRM6 | 1 | 8 | slot4 idx6 −3 + struct idx6 −5 (=8 = 4×2) |
| 21 | enemy-12 | MG | 3 | 10 | slot1 idx4 −1 + struct idx6 −1 (Rex) |
| 22 | Jason | LL | 3 | 5 | slot4 idx1 −6 + struct idx0 −2 |
| 23 | Jason | ML | 3 | 5 | struct-only idx1 −5 (armor already 0) |
| 24 | Jason | SL | 3 | 5 | struct-only idx4 −1 (depleted; mechanism now CONFIRMED by dr6 shot39: last-shot intervals run into the post-battle template restore — unwritable, always exclude) |
Corpus: 20 dr5 records (`dr5_s00..s22` minus s12/s15/s18/s23/s24 + s11 miss;
`s11` included as the clean-miss record) → `shots-v1.json` 87→107,
`agree 107/107 (D1 0, D2 0, D3 0)`. Struct-only hits (s12/s15/s18/s23/s24)
are real damage on depleted locations (armor already 0) — filed as the
anti-infantry alternative hypothesis with a concrete check (track `C614`
per-trip next time; a depleted-mech-location hit looks identical in the
current record set). RNG-walk verification (`qN.rng` → draw model →
`aN+1.rng`) stays open: q→a draws are always present and consistent with
hitloc-2D6 + tohit-2D6 (+ cluster for SRMs), but exact per-die attribution
is unproven — the corpus does NOT depend on it (D1 checks reachability only).
Gap ledger for the next live run: (1) `C614` infantry records per trip,
(2) full-color text capture (prologue actor names), (3) per-trip armor AND
struct with the struct-index map pinned down, (4) C1 spawner mapping.

### dr6 full reconstruction (2026-12-15 — CLOSED: 40 shots, 35 corpus records, zero D-check failures)
Second auto-pilot battle, same rig + `C614` unit records per trip + Verbose
messages (full transcript in 1bpp): `2 Mechs + 5 humans`, computer pilots,
graphics Yes. 79 trips (41× `0A47` incl. init a00, 38× `0971`). Arrival
pairing (pair each q-arrival with the NEXT a-arrival) verified by weapon
constancy `[BP-72]` 38/38 — the numbering pairing breaks mid-battle because
of the q-less class below (constancy violations started at s20 under
numbering; arrival pairing restores 38/38 + hit⟺roll≥TN 38/38).
| # | att | weapon | TN | roll | damage (armor + struct) |
|---|-----|--------|----|------|--------------------------|
| 0 | enemy-13 | ML | 7 | 4 | MISS (clean) |
| 1 | Jason | ML | 6 | 10 | slot4 idx0 −4 + struct idx0 −1 (=5) |
| 2 | enemy-12 | ML | 5 | 2 | MISS (clean) |
| 3 | enemy-12 | MG | 6 | 4 | MISS (clean) |
| 4 | Rex | ML | 3 | 8 | slot4 idx5 −4 + struct idx5 −1 (=5) |
| 5 | Rex | SRM6 | 4 | 9 | slot4 idx1 −6 + struct idx0 −2 + idx1 −2 (=10; cluster accounting open) |
| 6 | Rex | ML | 0 | 3 | slot4 idx2 −5 (TN=0 auto-hit) |
| 7–11 | enemy-12 | MG | 3 | 9/9/4 | slot1(Rex) −2 each (idx2/idx0/idx4) |
| 12,13 | enemy-13 | MG/ML | 3 | 10/6 | slot1 −2 / idx1 −5 (Rex) |
| 14 | enemy-13 | Kick | 5 | 6 | slot1 idx7 −4 (kick TN reads 5, no forced-3) |
| 15 | Jason | ML | 5 | 5 | slot5 idx6 −3 + struct idx5 −2 (=5) |
| 16,17 | Jason | SL | 5 | 7/11 | slot5 idx0/idx7 −3 |
| 18 | Jason | LL | 5 | 5 | slot5 idx4 −8 |
| 19 | **QLESS** Jason ML | 4 | 9 | slot4 idx6 −3 + struct idx5 −2 (=5; no 0971 trip) |
| 20 | Rex | ML | 0 | 10 | slot5 idx6 −5 (TN=0) |
| 21 | enemy-13 | MG | 3 | 6 | slot1 idx4 −2 (Rex) |
| 22 | Jason | SL | 4 | 10 | struct-only slot4 idx2 −3 (HELD OUT) |
| 23 | enemy-13 | ML | 3 | 9 | slot1 idx1 −1 + idx4 −1 + struct idx1 −3 (=5 two-loc; hitloc omitted) |
| 24 | Jason | SL | 4 | 10 | slot4 idx6 −3 |
| 25 | enemy-13 | Kick | 5 | 8 | slot1 idx2 −4 (TN 5) |
| 26 | Jason | LL | 4 | 7 | slot4 idx4 −3 + struct idx6 −5 (=8) |
| 27 | Jason | ML | 4 | 11 | slot4 idx4 −1 + struct idx2 −1 + idx4 −3 (=5) |
| 28/32/38 | Jason | SL | 4/5/5 | 9/12/6 | struct-only (HELD OUT: slot4 idx4 −3; slot5 idx6 −3; slot5 idx4 −1 + idx6 −2) |
| 29 | **QLESS** Jason ML | 5 | 4 | MISS (no 0971 trip; clean, no damage) |
| 30 | Rex | ML | 0 | 10 | slot5 idx4 −2 + struct idx4 −3 (=5; TN=0) |
| 31 | enemy-13 | MG | 3 | 4 | slot1 idx4 −2 (Rex) |
| 33 | enemy-13 | Kick | 5 | 6 | slot1 idx7 −4 (TN 5 ×3) |
| 34 | Jason | SL | 5 | 11 | slot5 idx0 −1 + struct idx0 −2 (=3) |
| 35 | Jason | LL | 5 | 5 | slot5 idx1 −8 |
| 36 | Jason | ML | 5 | 6 | slot5 idx7 −5 |
| 37 | Jason | SL | 5 | 2 | MISS (clean) |
| 39 | Jason | MG | 5 | 10 | post-battle restore in interval (EXCLUDED, cf. dr5 s24) |
Corpus: 35 dr6 records (`dr6_s00..s37` minus struct-only 22/28/32/38 minus
restore 39, + 2 qless as `dr6_s19/s29_*_qless`) → `shots-v1.json` 107→142,
`agree 142/142 (D1 0, D2 0, D3 0)`. Rng states: paired `q.rng→a.rng`,
qless `prev-trip.rng→a.rng` (reachability holds everywhere).
Findings that close dr5 threads:
- **Struct-only class ×4 more** (shots 22/28/32/38, all Jason SL, roll≥TN,
  struct-only on depleted armor). dr5 s12/s15/s18/s23/s24 are almost
  certainly the same class — the anti-infantry hypothesis is DISFAVORED
  for all of them (no counterevidence left except the transcript-proven
  human kill below, whose record mapping is still open).
- **s24/restore mechanism CONFIRMED**: dr6 shot39's interval (a40→post)
  contains the post-battle template restore (armor +4..+8) — exactly the
  dr5 s24 shape. Rule: last shot's interval is unwritable, exclude it.
- **`C614` verdict**: ZERO changes in any of 8 records across the whole
  battle (pre→post included). `C614[0-2]` are OUR pilots' records (Jason/
  Rex/Russ character sheets — all in mechs, never hurt). It is the WRONG
  array for enemy casualties, and the dr5/dr6 struct-only shots are NOT
  infantry fire. Enemy-human HP lives in the unmapped combat-state
  segment (burst block at `1000:4744` indexes it via ES; next run must
  snapshot ES:actor-base per trip — see §23).
- **Q-less (0A47-only) shots ×2**: both Jason ML (prologue-verified:
  `Jason's Mech uses a Med Laser on an enemy Mech.`), TN 4/5, rolls 9/4
  (hit HW + clean miss), full ML-5 damage accounting on the hit. **RESOLVED
  by dr8 (§22 dr8 section): Q-breakpoint trap flake (~1–2%; the R-trail proves
  the hitloc 19DD call executed without a Q-trip). Retract the "second weapon"
  pattern as small-sample noise (dr8's case is enemy MGm).**
- **SI fully decoded (both sites)**: `SI@0971 = attacker_slot × 0x7D`
  (re-verified); **`SI@0A47 = weapon_idx × 0x11`** (SL 255, ML 272,
  LL 289, MGm 391, SRM6 527, Kick 544 — exact, all 40 shots). Closes the
  "a-trip SI" open item from dr5.
- **TN=0 band ×5** (shots 6/8/10/20/30 — ALL Rex ML, all hit). Mechanism
  open (range-0? downed target?); cf. dr5's mid-battle TN drop 8→6.
- **Battle-init buffs**: pre→a00 armor INCREASES (slot1/4/5 +1..+8) —
  staging restores/buffs before round 1 (scope open, T5-irrelevant).
- **No-graphics quick-resolve CONFIRMED**: answering No to `See combat
  graphics` resolves the battle with ZERO trip executions (breakpoints
  never fired) — text-mode skips the per-shot path entirely. Mode
  matters for instrumentation; all corpus battles must use graphics Yes.
- Transcript (Verbose, 1bpp-readable): `Rex's Mech uses a Med Laser on
  an enemy human. Hit! Killed him!` — mech-vs-human kill PROVEN as an
  event class; unattributable to a specific trip here (panel
  accumulation), record mapping open.
Harness lesson: two drains re-snapped tags a30..a40/q28..q37 (drain4
overwrote drain3's 21 files); surviving files verify clean as battle
shots (arrival pairing + constancy + hit-logic all green), but the
overwrite mechanism is unconfirmed (scavenge-code trips vs resumed
battle). `next_idx` verified sound post-hoc (returns 41/38). Sessions
spanning a mid-battle scavenge page should snapshot BEFORE pressing
through wrap-up keys.

### dr7 full reconstruction (2026-12-15 — CLOSED: 29 shots, 25 corpus records, zero D-check failures)
Third battle, new rig: 4 breakpoints (E=live `0x14E29`/link `0x13659` early compare, Q=0971, C=live `0x1506A`/link `0x1389A` cluster, A=0A47) + C614 records + Verbose. Manual-mode setup (computer=No default) with per-unit Computer handoff; `2 Mechs + 5 humans`. 72 trip snaps (41×Q, 30×A incl. init a00, 1×C, **0×E**) + 14 orphans. Arrival pairing with orphan-skip (pair each non-0x81 q with next a): constancy 27/27, hit⟺roll≥TN 27/27.
| # | att | weapon | TN | roll | damage |
|---|-----|--------|----|------|----------|
| 0 | enemy-12 | SRM2 | 3 | 7 | slot0 idx0 −2 (+c00 cluster roll) |
| 1 | enemy-13 | MG | 9 | 3 | MISS (clean) |
| 2 | enemy-13 | ML | 5 | 9 | slot0 idx3 −5 |
| 3/6/11/16/21/23 | Jason | SL | 7/5/5/4/4/4 | 10/7/7/8/8/7 | slot4/5 −3..−4 each (one two-loc: shot25 omitted hl) |
| 4/19 | Rex | ML | 2/0 | 6/5 | slot4 idx6 −5 / slot5 idx1 −5 (TN=0 again) |
| 5/10/15/20/24 | enemy-13 | MG | 6/3/6/3/3 | 11/5/7/6/4 | slot0/1 −2 each |
| 7 | Jason | LL | 5 | 5 | slot4 idx2 −5 + struct idx2 −3 (=8) |
| 8 | enemy-12 | Kick | 8 | 7 | MISS (clean; TN 8 not 5) |
| 9/18 | **QLESS** Jason ML | 2/4 | 9/5 | slot5 idx6 −5 / idx6 −1 + struct idx6 −4 (=5; no 0971) |
| 12/13 | enemy-12 Kick / enemy-13 ML | 5/3 | 11/11 | slot0 idx2 −4 (=Kick 4) / slot0 idx1 −5 |
| 22 | enemy-13 | ML | 3 | 5 | slot1 idx4 −5 |
| 14/17/26/28 | Jason | SL | 4/4/5/4 | 7/7/6/7 | struct-only (HELD OUT ×4) |
Corpus: 25 dr7 records (`dr7_s00..s27` minus struct-only 14/17/26/28, + 2 qless) → `shots-v1.json` 142→167, `agree 167/167 (D1 0, D2 0, D3 0)`.
Findings that close threads:
- **ORPHANS = 0x81-CLASS SILENT SHOTS — CLOSED (14 cases + dr2 t01 retro-explained).** Every unpaired q-trip carries a personal weapon with the 0x80 bit set in table byte `+0x2EE4` (live-verified: Shortbow `0x81`, Crossbow `0x88`, Pistol `0x65`, Rifle `0xF0`; mech weapons all clear). Code path: 0971 executes (hitloc roll), then link `0x1387D` `test es:[si+0x2EE4],0x80` → `jmp 0x13B53` silent exit — no cluster, no tohit, no result, no damage. All 14 target combat-0 (Jason) with SI=0 (infantry firer encoding unmapped). dr2 t01 (Crossbow, 0971-only, no result) was this class all along.
- **`[BP-0x28]` = TARGET combat slot** (not actor). Map: combat 0→story 0 (Jason), 1→1 (Rex), 12→4, 13→5. Verified on all 27 paired shots (damage slot always matches). Combat≠story for enemies (roster note independently confirmed).
- **Q-less ×2 more** (shots 9/18, both Jason ML per order+target pattern, siA=272, TN 2/4, full ML-5 accounting). **RESOLVED by dr8 (same trap-flake class; dr8's case is enemy MGm — retract the Jason-ML/second-weapon pattern).**
- **Path A (0x13659 early compare) NEVER taken** [SUPERSEDED BY DR8: E-site fired 12× — Path A is the anti-infantry path, see §22 dr8]:
- **TN=0 Rex-ML band hardens** (6th case, shot19 TN 0 roll 5): all TN=0 shots ever observed are Rex ML (dr6 ×5 + dr7 ×1). Mechanism open.
- **Kick TN varies**: 5,5,5 (dr6) + 5,8 (dr7: shot12 TN 5 hit, shot08 TN 8 miss). The kick override (TN=3 downstream) does not flatten the compare value.
- Manual-mode UI lesson: order menus replace prologue panels, so q-less attacker attribution is by pattern+target (caveated in records); use full-computer mode for transcript capture.
- Harness: manual setup needs per-unit Computer handoff (Jason: up×4+enter; Next Unit; Rex: up×2+enter, down×4+Begin); key-wait stalls need space-nudges between drains; snapshot BEFORE wrap-up keys (stall6 clean: 1-byte kill-flag diff only); the 6-human opener fled instantly (1 orphan q00) — re-trigger for real fights.

### dr8 full reconstruction (2026-12-15 — CLOSED: 42 shots, 42 corpus records, zero D-check failures)
Decisive battle: 5 breakpoints (E=live `0x14E29`, Q=0971, C=live `0x1506A`, A=0A47, **R=live `0x31AD` = shipped 19DD 2D6 entry**, verified by byte-match + disasm `xor ax,ax; call 19DD+die+die`), full-computer setup, `1 Mech + 4 humans`. 299 trip snaps (41×Q, 42×A, 12×E, 0×C, ~200×R incl. map-idle noise from seg `0x0728` + text-module `0x0FAE` R-trips) + full transcript.
**The R-trail pairing model (definitive — subsumes arrival pairing):** every live 19DD call carries its caller's return address on the stack, so each shot's full chain is attributable: paired shot = Q→R(`ret 1465:0976`)→R(`ret 1465:0A47`)→A, verified on ALL 42 paired shots with constancy + TN/roll/hit holding throughout; orphan (0x81) = Q→R(0976) only, then silent exit (4 cases, all Rifle, incl. dr2 t01 class); E-run = E→R(`ret 1465:07DE`) only, silent w.r.t. mech arrays (12 trips, 5 runs: 4/1/1/1/5); cluster gate: the lone C-trip was dr7's `c00` (SRM2 cluster roll — see below; not a flag-1 MGm shot; dr8 had 0×C).
| # | att | weapon | TN | roll | damage |
|---|-----|--------|----|------|----------|
| init | — | ML | 5 | 9 | slot5 idx2 −5 (battle-init) |
| 0-16 (sel.) | Rex/en-13 | ML/MGm/SL | 2-9 | — | mixed (see corpus; includes 2 clean misses) |
| 17-22 | mixed | MGm/ML | 3 | — | slot1 struct-only −1 + idx4 −1 (Rex depleted) |
| 23+ | Jason/en-13 | ML/SL/LL | 4-5 | — | slots 0/4/5 (see corpus) |
Corpus: 42 dr8 records (`dr8_s00..s41` minus init a00; orphans/E/c00 excluded) → `shots-v1.json` 167→209, `agree 209/209 (D1 0, D2 0, D3 0)`. **Rule change (documented): struct-only and 0-armor hits are now FILED with the observed hitloc** (previously held out for lack of hl; hl is now directly read at every A-trip, so the hold-out rationale is gone; dr5–dr7 records stand as-is).
E-run firers (prologue-verified transcript): `Rex uses a Rifle on an enemy human.` (E-run #1 = 4× Rifle burst), `An enemy human uses a Shortbow on Rex.` (e06/e09, B28=5), `Jason's Mech uses a Med Laser/LargeLaser on an enemy human.` (e07/e10/e11 + verbatim `Hit! Killed him!`). Template keys on WEAPON class, not mount state (`'s Mech` iff mech-class weapon). Rex fires paired ML twice (q00, q06) then Rifle E-runs from e00 on while his mech survives soaking damage; C614[1]+0x0C flips 1→8 exactly at e00 and his pilot record takes -3 armor/-3 health beside e06. OPEN micro-question: dismount vs weapon-loss switch vs template-only (decisive test: ML-arm actuator/crit state at e00 + C614+0x0C semantics); does not affect pairing/corpus/TN/damage.
Findings that close threads:
- **Q-LESS = TRAP FLAKE — CLOSED (6th case a22, with full R-trail).** a22 (enemy-13 MGm, TN 3, roll 8, HIT, struct-only −1) shows `r134 ret 1465:0976` + `r135 ret 1465:0A47` immediately before it and NO Q-trip anywhere in between — the hitloc 19DD call EXECUTED (its return address proves the caller) but the Q-breakpoint never fired. Static re-verified exhaustive (no CFG path; single caller `fcn.00014D34@0x10C39`; CS constant 0x1465; no indirect branches found): the code path cannot skip 0971, so the breakpoint missed a real execution (~1–2% rate: 6 misses / ~350 Q-executions across dr5–dr8; dr5 clean). **Retraction:** the "Jason ML second weapon" pattern was small-sample noise (4/5; dr8's case is enemy MGm). Corpus, hit logic, and the port are unaffected (all depend on observed rolls, never on trip counts); R-trail pairing is now the REQUIRED verification (arrival pairing alone can be fooled by a missed trip).
- **Depleted-absorption universal rule (transcript-proven ×3).** Hit ⟺ roll ≥ TN holds with ZERO exceptions (130+ shots); damage lands iff the location has anything left: 0/0 armor+struct absorbs silently (`Hit Left Arm`/`Hit Left Torso`/`Hit Center Torso` all confirmed on-screen with zero array change), struct-only depletes by the remainder, no overkill is recorded. Which location is hit comes from `[BP-0x60]` (observed every shot; story codes `0x11`=LA, `0x12`=LT, `0x15`=CT per transcript; always equals damaged armor idx + `0x11` where damage exists).
- **Path A (0x13659) = ANTI-INFANTRY fire — found live (12 E-trips).** E-runs target infantry slots (B28=17/19) with mixed weapons (Rifle/Shortbow + Jason ML/LL), each E-trip followed by exactly one R(`ret 07DE`), never by Q/A, never touching mech arrays. Prologues: `Rex uses a Rifle on an enemy human.` / `Jason's Mech uses a Med Laser on an enemy human. Hit! Killed him!` — the anti-infantry event class (dr5/dr6 transcript flukes) is now routine and attributable. Routing rule refined: **the fire routine dispatches by TARGET class** — infantry targets (B28 ≥ 0x10, incl. 17/19) take Path A (E-roll, infantry records unmapped); mech targets take Path B (full 0971→0A47). The 0x81 orphans are the mirror image (infantry weapons vs MECH targets → Path B → hitloc roll → silent exit). Player foot infantry was never fielded, so Path A never fires for us; the burst-cap-4 shape (E-run #1: 4× Rifle) matches docs §23.2.
- **Machine facts reconfirmed at scale:** TN=`[BP-0x30]` (`cmp ax,[bp-0x30]`); SI@0A47=weapon×0x11; SI@0971=firer×0x7D (`0/125/1500/1625` = Jason/Rex/enemy mechs, prologue-verified); B28=combat-target slot (map 12→4, 13→5, 0→0, 1→1 — damage + prologues agree on all 42).
- Open threads, all bounded: (a) c00 RESOLVED — dr7's lone cluster-gate trip is a legitimate SRM2 cluster roll (`[BP-0x48]=0x1D`, `SI=0x1ED`, TN 3, hitloc `0x11`, pool 2); not a flag-1 MGm shot, dr8 had 0×C; (b) the 0x0FAE:11e2 19DD caller — ROUTING + V0 + arg1 CLOSED LIVE 2026-12-16 (dosbox rig: 10 site-trips + 37-stop mech battle; site1 = main path, site2 = Route-B-transfer-only, doubles = consecutive passes, guards always `[0x1C,0x23]`, same-shot pairs A-time `[BP-0x60]` `0x11–0x18` → guard `+0x0B` (`0x11→0x1C`, `0x12→0x1D`, `0x13→0x1E`, `0x16→0x21`, `0x17→0x22`, `0x18→0x23`), `AX` = `0x7D×[BP-0xC]` with `[BP-0x0C]` = normalized target index (`B28−8` for ≥0xC), `SI` = `[BP-0x48]×0x11`, `.Critical!` ⟺ invocation 6/6, marking gated 4/17): remaining bounded opens are initial-pool computation and which A-hits bypass the crit guard; see memory-map §33/gap 12 for the full record); (c) E-run firer attribution beyond prologues (SI is weapon-derived by E-time; B28=target confirmed, firer only via text); (d) enemy-human HP array — FOUND (16×0x11 record array `ES:0xC614` — same as pilot records; enemy infantry = indices 8–15; Path A writes `+0x0E` armor/`+0x0F` health; live E-site frame + array read; damage delta still unobserved).
Harness notes: R-breakpoint at shipped-19DD entry (live `0x31AD` = file `0x4DDD` = link `0x19DD`, seg `0x017D`) catches every 2D6 incl. spawner/morale/text rolls — filter by retaddr seg (`0x1465` = fire routine); map-idle `0x0728`-loop R-churn (~70 trips) is pre-battle noise (fast-path it: resume without snap); tag slices must use regex (`snap_XX` `[5:8]` aliases r100+); stack offsets must be explicit hex (`-0x30` ≠ decimal `-48` in `raw[]` arithmetic — three scripts mixed these up before the corpus runs).
---

## 23. INFANTRY / SOLDIER COMBAT (personal weapons & armour)

Infantry ("soldiers") are full combat units — player infantry in slots 4-11, enemy infantry in
slots 16-23 (see §23.4 slot map; §20.1 "slots 8-15" are population *record* indices).
They use the **personal weapons** (weapon table entries 0-14: Cudgel, Knife, Sword, VibroBlade,
Shortbow, Longbow, Crossbow, Pistol, Rifle, MachineGun, SR Missile, Inferno, LaserPistol, LaserRifle,
Flamer) and **personal armour**, and are stored as **17-byte character records** (not 125-byte mechs).

### 23.1 Character record (17 bytes; see `formats/memory-map.md` §Infantry Character Format)

| Off | Field | Off | Field |
|-----|-------|-----|-------|
| `+0x00` | character id | `+0x09` | skill: Tech |
| `+0x01` | Body | `+0x0A` | skill: Medical |
| `+0x02` | Dexterity | **`+0x0B`** | **equipped weapon type** (index into the weapon table) |
| `+0x03` | Charisma | `+0x0C` | (unused) |
| `+0x04` | Bows & Blades | **`+0x0D`** | **armour type** |
| `+0x05` | Pistol | **`+0x0E`** | **current armour value** |
| `+0x06` | Rifle | **`+0x0F`** | **current health** |
| `+0x07` | Gunnery | `+0x10` | (unused) |
| `+0x08` | Piloting | | |

### 23.2 Burst fire — verified in the decompilation (`1000:476D`–`47B9`)

Infantry actors are forked at `1000:4744` (`4 ≤ actor < 0xC` → burst path; all other
actors → `47B9`). Each infantry **burst is capped at 4 shots** via a per-(slot,
**skill-class**) counter — correcting the earlier "per-(unit, weapon)" description:

```
# DS:[0x5648] = combat-state segment; actor = [BP-0x2], weapon = [BP-0x48]
[BP-0x22] = weapon_table[weapon].byte[+0x10]   # skill class of the picked weapon (1000:4750)
cur = ES:[actor + 0xD360]                       # skill class last fired (NOT the weapon)
if (cur == [BP-0x22]):
    ES:[actor + 0xD358]++                       # consecutive-shot count
    counter = ES:[0xC5D4 + actor*0x11 + skill]   # per-(slot,skill) byte, NOT +weapon
    if (counter < 4) ...                        # CAP = 4 (1000:479A)
else:
    ES:[actor + 0xD360] = skill; ES:[actor + 0xD358] = 0   # new weapon: re-arm
```

- `D360` holds the **skill class**, `D358` the consecutive count; the `C5D4` counter is
  indexed by **skill class** (`+0x0B` record → `+0x10` table byte), so switching weapon
  *within* a skill class keeps bursting while switching *across* classes re-arms.
- Quirk (OPEN micro-item): the `counter >= 4` branch (`1000:479A`) joins `47B9` exactly
  like the increment path — the cap's consumer is unlocated (no other `C5D4` reader in
  the gencode). The "cap at 4" is the site's intent, not yet its proven effect.
- Asymmetry (needs live-trace confirm): the burst block runs only for actors 4–11
  (player infantry). Enemy infantry (slots 16–23, `JGE 47B9`) skip it — single shots
  per activation, unless a second burst site exists.

So infantry fire a **burst of up to 4** with the equipped weapon. Weapon damage/heat come from the
same weapon table (`+0x0B` damage, `+0x0C` cluster column); the personal armour/health are the record's
`+0x0E`/`+0x0F` fields.

### 23.2b Damage & armour resolution — verified in the decompilation (`1000:4DF0`–`4E8A`)

Infantry have **two damage-absorbing fields** (armour value, then health), applied **per shot** of the
burst. Record base `BX = 0xC614 + rec*0x11`:

```
dmg = incoming_damage
arm = ES:[BX + 0xC622]                 # +0x0E  armour value
if (arm != 0):
    if (arm < dmg/2):  dmg -= arm;  arm = 0                 # weak armour absorbs & shatters
    else:              dmg >>= 1;   arm -= dmg              # strong armour takes half the hit
hp  = ES:[BX + 0xC623]                 # +0x0F  health
if (hp > dmg): hp -= dmg  else: hp = 0                      # overflow/spill kills
```

- The whole block is inside a per-shot loop (`[BP-0x34]`), so a 4-round burst can strip armour and then
  health across shots; **health `== 0` → the soldier is dead** (`1000:4E8A`).
- `+0x0D` (`0xC621`) is the **armour type** — **closed 2026-11-04 (C6)**:
  `0=None, 1=Flak Vest, 2=Flak Suit, 3=Lt Env Suit, 4=Hv Env Suit, 5=Ablative`.
  Name strings at file `0x3E852` (`None\0Flak Vest\0Flak Suit\0Lt Env Suit\0Hv Env Suit\0Ablative\0`,
  `DS:0x46A2`+); max-value table at file `0x3EF8B` = `DS:0x4DDB` = `[0,25,40,30,50,50]`
  (exact byte match — also confirms the `DS` base file `0x3A1B0`). Menu order in `ARMOR.BLD`
  (vest, suit, light env, heavy env, ablative) follows type order 1–5.
  Armour type `>1` halves the infantry movement allowance (`1000:3F24`, dup `183B:2474`:
  `JLE` at `1000:3F7A` skips the `SAR` for types 0–1). Display/repair path `0000:501B`
  resolves the name via far-ptrs (`seg 53F2:0x4E8A/0x4E8C`) and the max via `53F8:4DDB[type]`
  vs current `+0x0E` (`0000:513D/51C1`). Shop buy (`fn1CD3` case `0x09`, `1CD3:09C7→0A1E`)
  passes `(type=menu sel, value=4DDB[type])` to the equip-swap `fn0FDC_13DE`.
  **Price gate (decoded 2026-12-11, `fn1CD3` case `0x09`):** index = `[0x56B6]:w0178`
  (or `:w0168` if `bD316≠0`); price = 32-bit `dx:ax` from table `[0x4F44]/[0x4F46]`
  at that index; 32-bit funds check `tD372:tD370 >= price`, deduct on success,
  set `bD317=1`; price display via `fn1631_1FDF`; armour restore proper via
  `fn0FDC_13DE(slot, [...+0x4DDB])`. Rebuild mapping review (Track 2) stays open
  until the rebuild mirrors price-table + funds-check + success flag, not just
  the restore call. Enemy  generation (`fn0DAB_0C8F`, `0DAB:0EC2`) rolls `C621=RNG&3` (types 0–3 only) and
  `C622=fn0800_19DD+fn0800_19DD` (`19DD`=2D6, so 4–24); recruit/new-game zero the
  fields (`fn11B8_0D58`, `0170:4F07`). Saves confirm: `GAME1` P1 type 2/val 40 (full
  Flak Suit), `GAME5` P1/P2 type 2/val 40, enemies types 0–3 with partial values.
  Prior note corrected: `0000:501B` is a *read* (display), `0170:4F07` is new-game
  zeroing — neither is the equip write.
- So infantry survive roughly as `armour + health` HP, with a halving rule when armour is thick.

### 23.3a Infantry weapons used

The personal weapons (weapon-table entries 0-14, skill classes 0-2) — Cudgel, Knife, Sword, VibroBlade,
Shortbow, Longbow, Crossbow, Pistol, Rifle, MachineGun, SR Missile, Inferno, LaserPistol, LaserRifle,
Flamer — carry the weapon's `+0x0B` damage; the record's `+0x0B` picks which one is equipped.

### 23.7 Wounds — set in combat, tested by scans (closed 2026-11-04, P2)

**Set:** the post-fire/narrative damage path (`1AE8_08BC`–`08F1`) subtracts incoming damage
first from armour (`C622`), then health (`C623`); if `C623` reaches 0 the unit is dead
(`[BP-0x2C]=1`, slot later cleared to `C614=0xFF`); any surviving reduction leaves the
unit **wounded**. There is no separate wounded flag — wounded is a *derived* state.

**Test (two sites, same predicate):** occupied (`C614≠0xFF`) **and** `C623 ≠ 10×C615`
(current hp vs max = attr×10):
- `fn1431_000A` report branch (`D335≠0`): sets found-flag → prints `DS:0x25A4`
  *"Your characters need more time to recover."* if any wounded, else `DS:0x25CF` /
  `DS:0x2591` *"Nobody is wounded."*
- `fn1CD3` case `0x17` hospital head (`1CD3:0CF8`–`0D3C`): sets `bD325=1` if any wounded
  (gate for the heal UI; `D325==0` → exit path at `02DC`).

### 23.8 Hospital healing — cost, dice, caps (closed 2026-11-04, P2)

**Cases:** binary `fn1CD3` cases `0x17` (scan, `1CD3:0CF8`, exits at `0D12`) +
`0x18` (price+heal, `1CD3:0D44`) — two dispatches, not one (NOT `0x09`: `0x09` at
`1CD3:09C7` is *armour repair*, restoring `C622` to the `4DDB` max via `fn0FDC_13DE`;
the old `HOSPITAL_HEAL` label on `0x09` and the `EQUIP_CONSISTENCY`/`GARAGE_SERVICE`
labels on `0x17`/`0x18` in the rebuild docs are stale — see flags below).

**Cost:** doctor-hire price table `DS:0x4F6E` (file `0x3F11E`), dword-compared against
`D370/D372` and deducted (`1CD3:0D50`–`0D76`): index `D326` = `0` free (self-heal),
`1` Trainee 50, `2` Intern 100, `3` Physician 150, `4` Hack surgeon 200, `5` Full
surgeon 400, `6` Specialist 600, `7` Neurosurgeon 750. On insufficient funds the
failure path (`1CD3:0D92`) messages and adds 25cr (`D370 += 0x19` — purpose OPEN).
The BLD "flat fee" line ("Get healed", 2-digit marker) is display text; the charged
amounts are the code table above (marker→digit decode still OPEN, BLD-tooling).

**Effect** (`fn1431_000A` per-unit loop, `1431:01B4`–`01F5`, asm-verified — Reko's
`do-while` rendering drops the entry jump; the loop rolls **exactly N** dice):
per wounded slot: `heal = (N × d6 via 0800:19F3) × M`, `C623 = min(hp+heal, 10×C615)`,
where `(N,M)` come from table `DS:0x2601` (file `0x3C7B1`, 32 bytes) at
**index `= caliber + 4·tier`** (asm: `DI=tier·4`, `BX=caliber`, byte `[BX+DI+0x2601]`;
Reko's flat-sum rendering is wrong):
- `tier` = hired `D326` (1–7), or best party Medical skill (self-heal, `wArg04==0`).
- `caliber` = 1, +1 if `D450` (training complete), →3 if best-Medical≥3 & `D451`;
  hired override: 2 (`D326`≤2) or 4 (`D326`>2).
- `N` = low nibble (full byte when high nibble is 0 — same value), `M` = high nibble
  else 1. Rows (tier×caliber): t0: 1d6×1; t1: 2d6; t2: 2–4d6; t3: 3d6/4d6/6d6/1d6×10;
  t4+: mult rows (e.g. t6c4 `c2` = 2d6×12 ≈ 84, still capped at max).
- Worked: hired Trainee (50cr) = t1c2 → `0x02` → **2d6** ≈ 7 hp; self-heal post-training
  (cal 2, Medical 3) → t3c2 → `0x04` → **4d6** ≈ 14 hp; max realistic (t7c3) → `c2` =
  2d6×12.
- Curio (bounded, harmless): max-max (t7c4, index 32) over-reads the 32-byte table by
  one into text (`0xa3` → 3d6×10) — still capped at max hp, no gameplay effect.

**Entry paths:** hospital visit (`1CD3` case `0x17`: wounded scan → `D325`; `D326==0`
→ free `1431:000A(0)`, else price → `1431:000A(D326)`); SPACE-menu field heal
(`0800:2D72` → `1431:000A(0)`, free; wired M5.3b `a8111a3` via `bld_hospital_free`); encounter flow (`183B:1251` calls `0DAB:094B` and
sets `D335=0` at `125A`, sums missing HP, heals via `1431:000A(0)` at `12B4` if >0 —
post-combat state subset landed `6f74ce4`; L-AI-3b1 death/restart state subset landed
`41e85fc`; UI wiring/BLD-hospital cross-call OPEN). End: `D335=0x3F`
(healed), panel refresh. Attending physician named is the best-Medical party member
(`50708` name table); strings `0x252D/0x2538/0x2543/0x2553/0x256F/0x2587`.

**Not linked (OPEN, bridges to B10 day-cycle):** MedKit / Field Surgery Kit items are
sold (BLD prices display-only) and the walkthrough says kits speed recovery, but the
`1431` loop reads no kit state — the kit mechanic (passive tick healing?) lives in
the undecoded day-cycle code. The medical **seminar** (astronomical fee) presumably
raises Medical, feeding the self-heal tier above.

### 23.4 Infantry weapon selection + target logic — closed 2026-11-04 (C7)

**Weapon selection: infantry always fire the equipped weapon — there is no combat-time
choice.** The weapon-pick fork (`1000:5416/5422`) routes infantry actors (4–11, and by the
same shortcut actors ≥0x10) to the `542B` precomputed path; only mech actors (0–3, 12–15)
take the `45D9` per-stage `0AB2` recompute (§3.1). The shortcut reads
`C5DB[slot]` (slot <0x10) / `C597[slot]` (slot ≥0x10), which coincide **exactly** with the
equipped-weapon byte `+0x0B` (byte-verified address arithmetic, no live state needed):

- `C5DB + s·0x11` for s=4–11 → `C61F…C696` = records 0–7 `+0x0B` (player infantry weapons);
- `C597 + s·0x11` for s=16–23 → `C6A7…C71E` = records 8–15 `+0x0B` (enemy infantry weapons).

(The old WIP note blamed the `1000:5028` split — that fork is the *miss-path target*
branch below, not weapon selection.) Infantry "selection" therefore happens at equip
time (shop/story/spawn, §23.3), never in the combat loop. No ammo is decremented for
infantry (`47B9`–`4817`: actors <4 → `C74B` story ammo, `0xC`–`0x10` → `C363` enemy-mech
ammo, everything else → skip to `4817`).

**Target logic: infantry share the mech pipeline — no separate infantry targeting
exists.** Targets come from the shared per-(slot,stage) `0x3800` table (loaded at
`1000:5396`; filled by `1631:03AB` auto / `1543:0004`+player manual, §3.3); `0AB2`
is the *mech weapon-picker* (§3.1), not a target-picker. Infantry-specific deltas:
movement/LoS shared (`0971`/`2EBB`/`160E` at `469A`–`4744`, before the actor fork);
to-hit built in the shared `TN=[BP-0x30]` path with roster normalisation
`[BP-0x26]` (actor−4 for 4–11 = own record, actor−8 for ≥0x10, story `C79D`/`+2`-if-`C79B`
for <4, record `C3B5`/`+2`-if-`C3B3` for `0xC`–`0x10`) feeding the own-skill deduction
`TN −= C618[roster·0x11+skillclass]` (`1000:4C9B`); on a miss, targets in 4–11/≥0x10
skip the mech-aim tracer block (`1000:5028` → `524A`, bypassing the `5040`
`45CE`-vs-`[0x150]` check + `4279` projectile queue), with return-fire setup in
`4FE4`–`5028` (terrain/cover modifier `[0x32AE]` + weapon class `0x10`–`0x12` +
raw tile property `[0x3750]` in `0x10..0x3F` → `1000:63C6`).

**Combat slot map (reconciled):** 0–3 player mechs, **4–11 player infantry** (records
0–7), 12–15 enemy mechs, **16–23 enemy infantry** (records 8–15) — from the fork
boundaries (`4744`, `47E5`, `5028`, `5416`, `5422`, roster `actor−4`/`actor−8`) plus the
live slot-5 trace (enemies at 12,13 + 16,17,19,21,22,23). Population "slots 8-15"
(§20.1) are *record* indices; combat placement remaps them (in `183B_000A` —
remap proof OPEN).

### 23.3 Setup

- Encounter population creates up to **8 enemy infantry** (slots 8-15; 50% chance per slot) with a
  random personal weapon (`fn0DAB_0C8F`: weapon via `0xC61F` roll, 7× `0xC618` item bytes `RNG&3`,
  armour `0xC621=RNG&3` (types 0–3: None/Vest/Suit/LtEnv), `0xC622=19DD+19DD` = 4–24 where each
  `19DD`=2D6 via `0800:19F3` 1D6×2); HP/weapon state initialised via `fn0800_19DD` (2D6-based). See §20.1.
- Personal armour items (FlakVest, FlakSuit, Light/Hvy Environment Suit, Ablative) are inventory
  items purchased at the Armor shop (see `story/story-system.md` §17.11).

---

## 24. HEAT MANAGEMENT (mechs) — consolidated

> Heat is a **runtime combat resource**, not a build stat. Code: `1000:48E3` (gen),
> `0FAE:0C63` (dissipation; old labels `1000:0673`/`07D2`–`0883`), `1000:48FD` (to-hit),
> `1000:3EA9`/`3961` (effects). Verified 2026-12-17.

### 24.1 Generation (on fire)
Weapon heat = weapon **definition** record `+0x0D` (abs `0x2EE5`) `& 0x0F`, added to the firing unit's
pool: **player pool = `+0x92`**, **enemy pool = `+0x8A`** (segment `DS:[0x5658]`). Only mech slots
generate heat (party 0-3 / enemy 12-15); slots 4-11 and 16-23 generate none. Energy weapons still
generate heat.

### 24.2 End-of-round dissipation (no gradual cooling)
Runs once per round after all outer passes (guarded). For each mech — party slots 0-3 (story
slots 0-3) and enemy slots 12-15 (story slots 4-7):

```
pool(0x92, seg 0x55A6)  ──►  penalty(0x6E, seg 0x5598)   # penalty += pool + (u8)wLoc06
pool = 0                                                  # pool cleared
if (counter(0xD576, seg 0x55A8) != 0): penalty += 6; counter--   # heat "surge" carry-over
if ((s8)32AE != 0 && (u8)3750 < 0x10): penalty -= 4  # C legacy names heat_vis/heat_range; not heat
penalty = max(0, penalty); penalty = min(penalty, 0x1E)      # clamp 0..30
```

**`32AE`/`3750` provenance (verified 2026-12-18, live4 audit):** these are render-derived
map caches, not heat. `0800:0E4B` (combat overlay renderer; called after movement
`1AE8:127C`, after shot presentation `1AE8:14EC→1631:1F69`, and `1AE8:1D0C`) zeroes
`42F6[0..23]`, then for visible live units computes the cell offset from unit/cursor
coordinates and `[GAME:09ED]` (`map[0x7AD+cell]`):
- infantry `4..11/16..23`: `3750[slot] = prop`; `32AE[slot] = 0`, else `2` (or `4` if
  `(prop&0xF0)==0x20`) when `D346==0`, `prop<0xF6`, `(prop & table372[idx])!=0`,
  `(prop&0xF0)<0x30`; `table372 = {09,03,0C,06}`, `idx=2*((ry^cursorY)&1)+((d^cursorX)&1)`.
- mechs `0..3/12..15`: `45CE[slot]=map[0x795+cell]`, `4554[slot]=((ry^cursorY)&1)`,
  `3750[slot]=prop`; `32AE[slot]=0`, else `8` (or `0x10` when class `0x00/0x20` and
  low nibble `0x0F`) under the same `D346/prop/mask/class` guards with `mask = 4` if
  `4554` else `1`; DS:0x364/0x39E tables select the cell column.
Dead/offscreen slots (`X==FFFF`) are skipped and retain stale values (`32AE[12]` stays
`08` after slot12 dies). `0800:051B` refreshes only party `32AE` out of combat; init
`183B:0122` clears `32AE` and `3920=FF`. Computed values: ev193 live check slot0 prop
`42`→`3750=42, 45CE=46, 32AE=0`; slot1 prop `2C`→`3750=2C, 45CE=42, 32AE=8`.

`wLoc06` (verified in `0FAE:0C63` 2026-12-17; mode-byte interpretation corrected 2026-12-17)
starts at `(s8)order_mode + 1` — the same order-queue byte0 used by the attacker TN term:
stationary `0xFF`→0, Walk `0x00`→1, Run `0x01`→2, Jump `0x02`→3. If the result is 3 (Jump) and
the slot's accepted-move count `ptrArg04[slot]` (0..12) is >3, it is replaced by that count
(jump heat scales with distance >3). It then adds
`5*record[+0x75] − record[+0x26] − count(crit bytes == 0x22)`, plus the sign-extended pool
byte; only its low byte is added to the penalty. `ptrArg04[slot]` is the per-slot count of
**accepted non-zero movement steps** (`BP-120`, 0..12, incremented at `1465:113F`;
`[slot+0x78]` is the per-slot movement-table index). This is **movement heat**, not a terrain
term (the old "terrain" label was a misread of the `(s8)byte+1` sign-extension idiom). The C
port computes the full formula from `BattleUnit` fields (`move_mode` (renamed from `terrain`),
`round_count`, `crit_aux[0]`, `actuators[2]`, `crit_slots`, `heat_pool`). The original upper
clamp indexes only the outer group index (party slot g) even for the second (enemy) group — a
quirk the C port replicates. The exact identities of record `+0x75`/`+0x26` remain partly open.

So heat **never** cools gradually; it accumulates into a **penalty** that is only clamped and
occasionally relieved.

**Audit 2026-12-18 (`fn1631_0C63`/`0FAE:0C63`):** accepted-count indexing is per group
(party `ptrArg04[g]`, enemy `ptrArg04[g+0xC]`); C's per-unit `round_count` is faithful.
The upper clamp truly applies `heat[party g]` only (enemy heat never clamped; C replicates,
`v12`). C now also clears `heat_pool` for inactive mapped story slots (original clears at
0CFE→0E81). **Trailing loop 0EA5–0F1F decoded and implemented 2026-12-19 (v36, 44c06cb,
`battle_clear_empty_c614`):** for i=0..15, if `C614_record[i].byte0 != 0xFF` continue;
`unit=i+4` (if `unit>=0xC` add 4 → i8..15 map to 16..23); if `i!=0` set
`x[unit]=y[unit]=0xFFFF` (0x4036 then 0x4004); if `unit>=0x10` set `D55E[unit]=0xFE`;
if `i==0` set `D55E[4]=0x96`; C614 records unchanged.

### 24.3 Effects
- **To-hit penalty** (main effect): compare the penalty `0x6E` against thresholds **8 / 13 / 17 / 24**;
  **+1 TN per threshold met** (max +4). See §6.2.
- The penalty also feeds `penalty / 5` into combat state (`[0x5624]:0x4592`) and, at the **cap (30)**,
  a message path is taken (`0x3BCA`); separate **overheat text** paths exist (`0x3BF3`).
- No **shutdown**, no explicit **movement-MP** reduction were found — heat's proven effect is the
  to-hit penalty (+ the message/flag paths above). (Actuator/crit damage DOES cut
  movement points via a separate, heat-independent path — `183B:22BC`, §7.16.
  That mechanism reads actuator bytes, not heat pools, so it leaves this finding intact.)

### 24.4 Heat sinks — present but NOT modelled
Heat sinks exist as a mech field (offset still unverified — see the ammo-offset audit, §19) and as a
critical-slot item (`$22` in the templates), **but the dissipation code does not read them** — the
game does **not** subtract heat-sink capacity. Treat heat sinks as flavour/crit-slot filler.

### 24.5 `penalty/5` consumer — resolved
`penalty/5` is written to `[0x5624]:0x4592` (`1000:3EB1`), and that value is then read as a **non-zero
flag** — `CMP ES:[0x4592],0` at `1000:399C`/`39C6` — to gate a per-unit follow-up (a "unit is running
hot" branch, alongside the parallel flag `[0x5626]:0x377C` and message text `0x3BCA`/`0x3BF3`). It is
not a discrete numeric effect; heat's numeric effect remains the **to-hit penalty** (§24.3).

---

## 25. COMBAT TURN STRUCTURE (round → activation → unit → subphase)

> Derived from the **call order of the combat loop `1000:458C`** plus the verified formula sections
> (§2–§7, §24). This is the ordered "what happens each turn" view that was previously only implicit in
> §1. Verified pieces are marked; the loop-level semantics marked ⚠️ still need trace-confirmation.

### 25.1 Nesting

```
fn1465_000C  (combat handler; runs 12 outer passes then returns)
 ├─ init: clear 24 unit working slots (1465:001D .. 24 slots)
 ├─ OUTER index  [BP-0x4] = 0 .. 0xB   (12 passes; 1465:0FF9 CMP 0xC)
 │    ├─ guarded by ES:[0x14A] (from DS:[0x5630]) != 0; if 0 the pass does no work but still advances
 │    └─ UNIT loop  [BP-0x28] = 0 .. 0x17  (24 slots)
 │         └─ ATTACK sub-phase  [BP-0x42] = 0 .. 0xB   (12 stages: 0x535A INC / 0x535D CMP 0xC)
 │              ├─ stage 0xB = kick/skip (unit>=0xC normalised to -8, actuator nibbles +0x24/+0x25 bit3;
 │              │    both set -> weapon 0x20, else 0x80 and stage row = 0xFF)
 │              └─ stages 0..0xA: target from [0x564E]:unit*0xC+stage+0x3800 (0xFF skip, 0x80 bit skip),
 │                   action check 0FAE:0F24, movement, presentation, LoS/range, then per-class fire path
 ├─ after all 12 passes: heat dissipation 0FAE:0C63 once (guarded by [0x14A])
 └─ exit (no side-alive/win check inside the handler)
```

> **Corrected:** `[BP-0x42]` is the **per-unit attack sub-phase** (12 stages), **not** a round
> counter; the outer counter is `[BP-0x4]` (12 passes), and the unit index is `[BP-0x28]`.
> **End of round** = heat dissipation (§24.2) once after all 12 outer passes.
> **C port (2026-12-17):** `battle_run_round_staged` implements the 12-pass × 24-unit × 12-stage
> scan over the `target_table[24][12]` (`0x3800`) cells (bit `0x80` consumed, dead-target cell
> `0xFF` skip + continue scan, one action per unit/pass, stage `0xB` mech kick/skip via actuator
> bit 3, `combat_active` = `[0x14A]` pass+epilogue guard, heat once after passes); `0FAE:0C63`
> part 1 target-table cleanup (`cell &= 0x7F`, dead target → `0xFF`, before dissipation) is in
> `battle_dissipate_heat`; `battle_run_round` is a legacy wrapper placing each per-unit order at
> stage 0 so single-shot scripted vectors are unchanged. **Later slices closed the runner gaps**
> (`battle_run_round_ai`/`manual`/`exec` in §3.9/§3.11; L-AI-1 loop wiring in §20.3b).
> **Still open:** epilogue `17BB`/detail presentation, full `0FAE:10A2` corner cases,
> post-combat presentation/menus and loop wiring (L-AI-3b1 `41e85fc`, L-AI-3b2 `bbcb104`
> state subsets landed), C1b spawner integration/`28DB` (C1a library landed `a12fb6d`),
> map gate provenance/unit4..11 model.

Unit-class boundaries checked: `0x04` (player lance 0-3 → combat units 4+), `0x0C`/`0x0D` (enemy mechs
12-15), `0x10` (enemy infantry 16-23) — see §1/§13.

### 25.2 Per-unit subphases (in call order)

| # | Subphase | Function(s) | Calculation / effect |
|---|----------|-------------|----------------------|
| 0 | stack frame | `19EF:2FDC` | alloca/`__chkstk` stack probe (alias of `207F:2FDC`; reserves locals) |
| 1 | **Act check** | `1000:0934` | action code; `AX ≥ 3` → unit skips its turn |
| 2 | **AI target** | `1000:0AB2` | `target = pref_table[0x7D·unit + 0x33 + stage]`, mask `0x7F`, keep `0x10..0x20` (§3) ✅ |
| 3 | **Movement** | `19EF:0971` (dir/LoS), `1631:0006` (step) | direction toward target; 1 tile/step; collision/bounds; step advances stored in slot's `40B4` path row (not fog) |
| 4 | **Targeting / LoS** | `1000:160E` (+`0000:2EBB`) | 8-dir ray-cast; blocked if `tile_prop >= t0150` (§5, §7a) ✅ |
| 5 | **To-hit build** | `1000:1554` ×2, tables | `TN = ret·2 + 4` (Kick→3) `+ skill(0x24,0x25)` `+ (0x32C6[0x30·slot]+1)` `+ 0x2D1A[..]` `+ 2 if 0xC79B≠0` `+ 1 per heat thresh 8/13/17/24` (§6.2) ✅ |
| 6 | **Hit roll** | `0000:30DD` / `30F3` | 2D6 ≥ TN → hit (§6.1, §6.7) ✅ |
| 7 | **Hit location** | `19EF:0BC0` (RNG) | `RNG & 0x8` → `[0x566A]:0x2E43` → offset `[BP-0x60]` (§6.8) ✅ |
| 8 | **Cluster** | `0000:30DD` | if `col>1`: `2D6·7 + col` → `[0x566C]:0x2E5E` hits; `dmg = per_missile × hits` (§6.6) ✅ |
| 9 | **Damage** | `19EF:1886`, `0B32` | armour → structure → **overflow** to next location (`0B32` slot-advance), crits (`19EF:1886`), ammo/explosion (§7) ✅ store |
| 10 | **Heat gen** | — | `weapon[0x2EE5]&0xF` → pool `0x92`/`0x8A` (§24.1) ✅ |
| 11 | **Post-fire** | `1000:5847`, `17BB` (msg), `159F`, `BDBE`, `17DC` | miss/hit/kill messages + presentation/cleanup; fully enumerated **§25.5** |
| 12 | **Infantry variant** | — | infantry slots 4-11/16-23 use the 17-byte record: burst cap 4 (4-11), armour `+0x0E`→health `+0x0F` (§23) ✅ |

### 25.3 End of round
- **Heat dissipation** (`0FAE:0C63`) runs **once after all 12 outer passes**, for party mechs
  (0-3) and enemy mechs (12-15): `pool → penalty` via `wLoc06`, pool cleared, surge `+6`, relief
  `-4`, clamps 0..`0x1E` (§24.2) ✅.
- Weapon/unit status, path-array/order updates, encounter-flag updates; the handler then returns to its caller.

### 25.4 Open
- ✅ **C1 resolved (static):** `[BP-0x42]` = **per-unit attack sub-phase** (0..0xB, `1000:535A` INC /
  `535D` CMP 0xC / `5310` set-exit / `547B` reset), **not** a round counter. Outer counter = `[BP-0x4]`
  (0..0xB). Still open: the exact meaning of the outer `[BP-0x4]` pass and the `[0x14A]` guard.
- ✅ **C2 resolved:** overflow uses a **jump table at `CS:0x118E`** (`1000:0B62`) to pick the next
  internal-structure location; armour `[0x11..0x18] → +0xB` (matching structure slot); `>0xA` returns
  unchanged (§7.8/§7.11).
- ✅ **C4 resolved:** `[0x5624]:0x4592` (= `penalty/5`) is read as a **non-zero flag** (`1000:399C`/
  `39C6`) that gates a per-unit follow-up (alongside flag `[0x5626]:0x377C`); it is not a discrete
  effect value.
- ✅ **C3 resolved:** the post-fire message path (miss/hit/kill strings + the `1000:5847`
  presentation routine) is enumerated in **§25.5**.

### 25.5 Post-fire message & presentation path (C3 — resolved 2026-09-29)

Enumerated statically from the Spice86 decompilation (`reko/gencode/GC12.cs`, the `1000:458C`
combat handler; `reko/gencode/GC13.cs`, `1000:5847`).

**a. The three combat messages.** The combat loop emits fixed strings through the text routine
`1000:17BB` (`ghidra_guess_1000_17BB_117BB` = Reko `fn1631_1DAB`), which forwards the far pointer to
the text renderer `1000:8055` **only when the text flag `DS:[0x2E38] ≠ 0`**:

| Message | Trigger in `1000:458C` | Pointer (DS = `0x3EDB`) | Renders |
|---------|------------------------|-------------------------|---------|
| **miss** | 2D6 < TN → `1000:4FCF` | `DS:0x3EDE` | `Missed!` |
| **hit** | 2D6 ≥ TN → `1000:50A3` | `DS:0x3EE7` | `Hit!` |
| **kill** | target health `[0x5648]:0x11·slot+0xC623 == 0` → `1000:4E95` sets `[BP-0x2c]=1`; emitted inside `5847`@`6095` | `DS:0x41FC` | `Killed him!` |

- On **hit** the string is followed by `1000:159F(hit-location offset [BP-0x60])` (per-location
  damage/crit hook); the hit flag `[BP-0x56]` is set to `1` (`1000:50A3`).
- On **miss** `[BP-0x56]=0` and `[BP-0x7C]=0`; unit visibility `[0x5662]:[slot+0x32AE]` decides the
  return-fire setup (`1000:4FEB`).

**b. The call site (`1000:521D`…`527A`).** After the message/damage path: `1000:0B32` advances the
damage slot (`[BP-0x60]=AX`, `1000:5220`); the training-dummy check `[0x564A]:0xE484` runs; then
**11 args** are pushed to `1000:5847` (`GC12.cs:5411-5455`):

| Arg | Source | Meaning (inferred) |
|-----|--------|--------------------|
| `[BP+0x06]` | `[BP-0x2]`  | acting unit slot |
| `[BP+0x08]` | `[BP-0x28]` | target unit slot |
| `[BP+0x0a]` | `[BP-0x48]` | weapon mount/slot (`0x20` = Kick) |
| `[BP+0x0c]` | `[BP-0x58]` | unused by `5847` (role unknown) |
| `[BP+0x0e]` | `[BP-0x6]`  | if ≠0, also refresh the target's name/panel slot |
| `[BP+0x10]` | `[BP-0x2c]` | **target-destroyed flag** → kill message + death bookkeeping |
| `[BP+0x12]` | `[BP-0x3a]` | **training-dummy flag** (set at `1000:5227`/`5391`) |
| `[BP+0x14]` | `[BP-0xc]`  | target story-slot id (kill writes `0x11·id+0xC614`) |
| `[BP+0x16]` | `[BP-0x56]` | hit flag (`1` = hit) |
| `[BP+0x18]` | `0x4314`    | far-pointer arg (`0x2A02:0x4314`) passed to `1000:1919` |
| `[BP+0x1a]` | `0x2A02`    | far-pointer segment |

**c. `1000:5847` structure.** Guards (`[0x5646]:0x2E3A`, `[0x5630]:0x14A` ≠ 0, else return), then:

1. Reads unit class/panel byte `[0x5648]:0xC620` clamped to `4` (`[BP-0x18]`) and unit screen
   coords (`[0x5638]:slot·2+0x4004` X, `[0x5636]:+0x4036` Y).
2. **Names/panels:** `0170:1732(slot)` → display byte `[0x5642]:slot+0x409A`, looped over the far
   pointer table `[0x5640]:+0x1F6` until `0xFF` (both units when arg5 ≠ 0).
3. **Weapon-class cue dispatch:** weapon slot `[BP+0xa]` selects a cue id passed to `0000:30BF`
   (→ `1000:9352`, played only while `DS:[0x15C] ≠ 0`): `<3 → 0xD`; `{0x9,0x13–0x17} → 0x3`;
   `==3 → 0x5`; `{4,5,6} → 0xB`; `{7,8} → 0x6`.
4. **Hit/miss presentation:** hit (`[BP+0x16] ≠ 0`, weapon ≥ 7) → cue `0x4` +
   `1000:1919`/`1983`/`9193`; miss → `1000:1919`. Panel animation branches on unit class
   `[BP-0x18]` (cue `0x1`).
5. **Kill (arg6 ≠ 0):** emit `DS:0x41FC`; mark target dead — `[0x5632]:slot·2+0x406A=0` (alive
   flag), `[0x5698]:slot·2+0x393C=1`, `[0x5648]:0x11·unit+0xC614=0xFF`, display byte
   `[0x5642]:slot+0x409A=0x7E`, `[0x567A]:slot+0xD55E=0`; draw `1000:4279(0x7E,X,Y)`, then
   play kill cue `30BF(0x8)` (entry w88: 3× `03EC`, see §28.1).
6. **Training dummy (arg7 ≠ 0, arg2 == 0xD, `[0x5660]:0xE48E ≠ 0`):** dummy/destruction FX chain
   `1000:7BF6`, `30BF(0x7)`, `1000:7C1A`, `1000:8D29`, `0000:2EBB`, `1000:B204`, `1000:BDBE`,
   `0000:3B0B`, `19EF:18EF` (impact VFX), `0000:254B`, `1000:9193`.
7. **Cleanup:** if `[0x5646]:0x2E3A ≠ 0`, clear the weapon→body map `[0x563C]:slot+0x396C=0xFF`.

**d. After `5847` (`527D`…`5344`).** If the internal-structure flag `[0x5676]:0x3986` is set:
`[0x564C]:0x4586=0`, and when `[0x5646]:0x2E3A ≠ 0` call `0000:5FB7(0x10,0)`. If
`[0x564C]:0x4586 ≠ 0` **and** `[0x5648]:0xC620 == [BP-0xc]` **and** `[0x5646]:0x2E3A ≠ 0` →
`0000:5FB7(0x5,0)`. **RNG note (inside `12C7`/`5847`):** the attack-clip site `1AE8:1AD6`
(`0000:5FB7`/`0800:48B7` = `play_anm`) is called only on hit ∧ widx>=7 ∧ `42F6[target]!=0`
∧ `[BP-0x24]!=0`, and its entry always consumes one raw `207F:0BC0` byte regardless of clip
index (clip index 1/3/4/7 does not change the count). The two `0D39`/`0D6E` calls in the
outer post-shot block (above) each consume one raw byte and at most one fires (`0D39` first
clears `0x4586`); neither gate fires in the tracked live4 capture. C models `1AD6`
(`BATTLE_DRAW_PRESENT_48B7`, `d1acfad`); outer `0D39`/`0D6E` are modeled by `battle_present_post_shot` (v37, dc9f9a2), and E48E room teardown by `battle_present_room_dummy` (v38). Then `1000:17DC` refreshes the panel, the attack stage is forced to `0xC`
(`[0x564E]:0x3800[0xC·[BP-2]+[BP-0x42]] |= 0x80`, `[0x5676]:0x3986=0`), `0000:2EBB` fixes the
projection and the cursor `0xA44B/0xA44D` is restored, then `[BP-0x42]++` starts the next sub-phase.

> **Result:** the "post-fire path" is now fully enumerated: 3 fixed message strings (miss/hit/kill),
> the 11-arg call into `1000:5847`, its weapon-class cue dispatch / name / panel / kill (cue `0x8`)
> / dummy-FX branches, and the stage-advance bookkeeping. The cue ids are **PC-speaker sound cues**
> (cue stream fully decoded, §28.1). **Audio policy (decided 2026-12-22):** C implements
> rudimentary SDL2 square-wave playback of the cue table (`0800:19BF`/`E4`); exact PIT/
> leaf hardware timing is HARNESS and silent-safe (see [`../btech-c/PLAN.md`](../btech-c/PLAN.md) M6.2). `arg4`
> (`[BP-0x58]`) remains the only
> unresolved detail.
>
> **Presentation pipeline (mapped 2026-11-08, live disasm — beam/missile skeleton):**
> `5847` setup (`17BB` transit → `19FC:1314` aim vector → `19FC:1ECE` 0x120-word buffer
> copy → `19FC:18EF` 13-row tile blit → `017D:0E4B` → `18BA:06C3` frame delay) →
> `1000:5528` 24-unit frame loop (active/coordinate checks, `0x32C6` cell updates) →
> `1000:542D` sub-phase slots (roster `[0x564E:0x3800]`, heat-gate `[0x6E]/[0x66]`, cursor follow) →
> `1000:4739` mech-FX (`0FAE:0F24` range gate, `0971` aim ×2, `0FAE:1BFE` confirm, heat/ammo books).
> Aim core `1314` + shape-select `19FC:13D9` (direction attrs → `1DE9:[0x272]/[0x273]`,
> shape id → `[0x2C9]/[0x2CA]`). `18EF` is a tile blitter, not a line primitive — beam/missiles
> are shaped sprites stepped per frame; exact stepper + shape bytes + class branch open
> (1–2 hops past `1000:4889`). `11B8:27C9` is a map marker, not the renderer.
>
> **12C7 calling convention (closed 2026-11-08, static + 20 live rows):** the single post-fire
> entry `1465:12C7` takes **12 stack words** (`DX:AX`=`2A0F:4314` struct ptr + 10 caller words +
> `CS`); entry `BX/CX/SI/DI` are **caller leftovers, not inputs** (verified: `BX` clobbered at
> `1329` without read; `SI` pushed-then-clobbered; `CX`/`DX`/`DI` never read in the 1700-line body).
> Surviving correlations (all consistent): `CX` mirrors damage (`0005` MedLaser / `0002` MG-class /
> `0000` clean miss; `19FE` once on a MedLaser-path miss — alternate miss code, mechanism open);
> `SI` = weapon_index × `0x11` (`0x10` MedLaser, `0x17` MG, `0x1D` SRM — `0x11` = weapon-record
> stride); stack `[BP-40]` = defender unit slot (0 Jason / 1 Rex); `[BP-72]` = weapon index
> (`×0x11`=SI; range-checked vs `0x0A/0x0B/0x19–0x1F` in-body); `[BP-88]` ∈ {0,1,4,5,6}
> (hitloc-related, exact encoding open); `[BP-2]` = `0x0C/0x0D` small int (likely round/phase
> counter, open); `DI`/`BX` defender-or-battle-linked (open — need a both-mechs-hit battle to
> split). Damage application `1465:0BC2` decrements `ES:[0x7D·u+off−0x38DC]` with
> `ES=[0x5648]`=**`0x2A0F` live-verified** → direct story writes via wraparound (`−0x38DC` mod
> `0x10000` = `+0xC724`), closing the no-copy mechanism independently. `0FAE:11AB` (crit
> equipment-damage flagger) call sites confirmed in the postfire path (`1465:0BDE/0C8D`,
> gated on hitloc `0x1C..0x23` + RNG). Probe guidance: keep logging regs as *context*,
> treat `CX` as the damage mirror; for T3, compare story `+0x11` round-to-round (no snapshot).

**e. Kill-noun selection incl. the Spectator gate (E1 — closed 2026-11-04).** The
`1AE8` narrative path (`1AE8:06C5`–`071B`, `UNBTECH_all.asm:35184`) picks the kill
noun printed via `1631:1DAB` (`=1000:17BB`): if `[0x2E38]==2` print `DS:0x3EA9`, then
unit `<0x10` → `0x3EB3` else `0x3EB9`; if `E48E≠0` **and** killed unit `== 0x0D` (13)
print `DS:0x3EC0` = *"a spectator."* (file `0x3E070`). So the Spectator is combat
slot 13 (second enemy-mech slot; story slot 5) **in room/dummy mode** (`E48E=1`, set
on room entry by `fn0FDC_1C9B`, `0FDC:1D20`; cleared on exit). Its static record is
index 6 of 8 in the `1A00` mech-definition table (file `0x2B85E`, 20t, mech ID `0x00`
= Locust alias, between JENNER and URBANMECH) with the standard 125-byte layout.
Save evidence that it spawns as a live random enemy: `GAME1` story slot 5 holds a
dead one (`\xFFpectator`, 20t, MG + MedLaser — kill-cleared `C614` byte with the
name retained). **Corrected 2026-12-19:** the `RNG%3` table at `[0x5436]:0x2DF8` is
static EXE data (3 far pointers to LOCUST/WASP/STINGER at `2965` file
`0x2B570/0x2B5ED/0x2B66A`), not runtime-allocated; `C530` is `C724-4*0x7D` and its
validity byte is the party story slot byte0. Spectator copy-path index 6 still OPEN.

### 25.6 Post-combat salvage phase (P1 — mechanics decoded 2026-10-13)

> The old premise ("no salvage wording in BLD texts ⇒ maybe no salvage") was **wrong**: the
> salvage system exists with 9 dedicated strings in the EXE string area (seg `3EDB`, file
> `0x3B05E…`, DS `0xEAE…0x1113` — byte-verified; genuinely absent from all 26 BLD files, and
> corroborated by the walkthrough: *"Salvages mech parts"*, *"you can also salvage weapons"*).

| DS off | String (abridged) | Phase step | Print site |
|--------|-------------------|------------|------------|
| `0xEAE` | ` and heat sinks` | tier-0 part-recovery suffix | table `DS:0xFA2[0]` (`0000:725D`) |
| `0xEBE` | `, heat sinks and weapons` | tier-1 suffix | table `DS:0xFA2[1]` |
| `0xED7` | `, heat sinks, weapons and structure` | tier-2 suffix | table `DS:0xFA2[2]` |
| `0xEFB` / `0xEFE` | `\r\r` + `%s uses his tech training to scavenge armor` / ` from the enemy 'Mechs.` | Tech armor-scavenge line (name printed between the two pieces) | `0000:7200` / `0000:723B` |
| `0xF40` / `0xF65` | `\r\rYou are able to scrounge together ` / ` C-bills worth of scrap metal from the destroyed 'Mech` | scrap award (`%s` = amount via `1000:8B23`) | `0000:761A` / `0000:7637` |
| `0xF9E` / `0xFA0` | `s` / `.` | scrap-line plural + period (via `1000:DA12`) | `0000:7652` (if >1 wreck) / `0000:7667` |
| `0xFAE` | ` %s is a qualified pilot without a 'Mech. Do you want to salvage one of the wrecks?` | Y/N: mech grant (`0000:3113(1)`) | `0000:7A65` |
| `0xFFF` | ` is inspecting the wrecks…` | inspection step (YES path) | `0000:7ABB` |
| `0x101D` | ` is salvaging a %s` | per-wreck attempt (`%s` = mech type via `1000:DA58`) | `0000:77C8` |
| `0x102F` | `\rNo chance to salvage this %s` | failed attempt | `0000:7965` |
| `0x104C` | `There are no more salvageable 'Mechs on the battlefield.` | exhaustion end | `0000:79E6` |
| `0x1085` / `0x10B5` / `0x10C6` | `You dig through the soldiers' pockets and find ` / ` C-bills in cash` / `, and confiscate their weapons` | pocket-looting | `0000:7B8F` / `7BDC` / `7C01` |
| `0x10E5` | `Do you want to drop your %s in exchange for a %s?` | mech swap Y/N | `0000:7C54` |

> Offsets above are the **code-verified print sites** (corrected 2026-10-13 — the old
> `0xEB3/0xEFF/0xF52/0xFD5/0x1003/0x101E/0x1030/0x1056/0x1099` pointed 1–13 bytes into the
> same strings; the tier-0 suffix truly starts at `0xEAE`, not `0xEB3`). All rendering goes
> through the text routine `1000:8055`; formatted lines are built in the `0x2A02:0x12` buffer
> by `1000:DA58`/`1000:DA12` (string insert) and `1000:8B23` (number→string after `0000:3FA2`).

Skills (file `0x3A953…`, NUL-separated run): **Bow & Blade, Pistol, Rifle, Gunnery, Piloting,
Tech, Medical** — display labels for the stats screen. Per-unit stored skills are the 3 bar
bytes `[C799]/[C79A]/[C79B]` of the `0x11`-stride unit record (rendered widths 3/2/2 —
see [`engine/viewport.md`](engine/viewport.md)) plus story-struct bytes `0x24/0x25`
(popcount → to-hit). **Which bar is "Tech" is still open** (see §25.6.4).

#### 25.6.1 Code sites (all in the Spice86 trace — `reko/gencode/GC5.cs`, `GC10.cs`)

| Routine | Role | Caller |
|---------|------|--------|
| `0000:71B2` (`ghidra_guess_0000_71B2_071B2`, `GC5.cs:5`) | Per-unit **armor scavenge + scrap** (no args) | victory path `1000:1ABA` loop `1000:2BFA` (slots 0-8, skip `C614==0xFF`/`C61D==0`) |
| `0000:76A9` (`ghidra_guess_0000_76A9_076A9`, `GC5.cs:1478`) | **Wreck→mech grant** (pilot loop + one wreck per YES) | `1000:1ABA` at `1000:2CFC`, guarded by bit-`0x80` flags + story occupancy |
| `0000:7AFB` (`ghidra_guess_0000_7AFB_07AFB`, `GC5.cs:2684`) | **Pocket-looting + mech swap** | `1000:1ABA` at `1000:2D01`, right after `76A9` |
| `1000:1ABA` tail (`GC10.cs:7180+`) | Victory resolution: wreck scans, outcome strings, `71B2`/`76A9`/`7AFB` calls, `D335=0`, position restore | `0170` main loop (walking-encounter trigger `RNG & bD330`, `bD310`/`bD346` guards, `GC0.cs:1541`) |

Helpers: `0000:414F` = wait-for-key (after every message); `0000:3113(arg 1)` = Y/N
prompter (non-zero = YES — the only Y/N reader; **no `CMP AL,'Y'/'N'` exists anywhere** —
Y/N answers arrive as a menu/index result, consistent with the 3× `Yes\0No\0` 2-option
menus at file `0x3AA30`); `19EF:0BC0` = RNG; `1000:41ED(slot,loc)` = prop test/replenish
gate; `0000:AAA6` = swap execution (details open).

#### 25.6.2 Actor selection — max-`C61D` unit (`0000:71CD`, `0000:76C1`)

Both `71B2` and `76A9` open with the same scan (slots 0-8, `0x11` stride, skip
`C614==0xFF`): `[BP-4]` = slot with the largest `C61D`, `[BP-6]`/`[BP-0x14]` = that value.
The actor's name prints from the far-pointer table `[0x5414]:C614·4+0x1CA/0x1CC`.

`C61D` is the **equip-slot-5 purchase count**: case `0x0F` (`1CD3:0C08`, 500 cr debited at
`D370/D372`) does `INC [0x11·slot+C61D]` + `OR [0x11·slot+C624],1` (`UNBTECH_1CD3.asm:1270`).
So the actor is the **most armour-upgraded unit**, and the tier gates below count upgrades,
not kills. (Consistent with `story-system.md` "C61D = equip slot 5" — it counts purchases.)

#### 25.6.3 Skill check — `0000:776E` (quirk: skill bars are outcome-redundant)

`76A9` tests story slot `[BP-2]` (`SI = 0x7D·[BP-2]`):

```
CMP [SI+C799],3; JZ pass     # bar 1 == 3?
CMP [SI+C79A],2; JZ pass     # bar 2 == 2?
CMP [SI+C743],0; JNZ pass    # C743 != 0?
pass: CMP maxC61D,4; JGE qualified
      [BP-8] = 0             # disqualified → fail path 7965
```

Net effect: qualified iff **`C743 ≠ 0` OR `maxC61D ≥ 4`** — every path through the
`C799`/`C79A` compares converges on the same `maxC61D ≥ 4` test, so **the two skill-bar
compares never change the outcome** (verified by branch analysis; likely a leftover).
There is **no Tech-value roll** — "tech training" is gated by upgrade count + `C743`,
not by a skill check vs RNG. Which bar (if any) is Tech, and what `C743`/`C744` mean
(`C743` set to 1 and `C744` set to 1 on grant, `0000:7932-795D`), remain open.

#### 25.6.4 Tier selection — far-pointer table at `DS:0xFA2` (`0000:724E`)

If `maxC61D > 1`, `71B2` prints the far pointer at `DS:[maxC61D·4 + 0xF9A]` (off) /
`+0xF9C` (seg) — an inline 3-entry table at file `0x3B152` (segment word `0x36DB`,
the relocated string segment):

| maxC61D | BX | Pointer | Suffix (verified target) |
|---------|----|---------|--------------------------|
| 2 | 8 | `36DB:0EAE` | ` and heat sinks` |
| 3 | 12 | `36DB:0EBE` | `, heat sinks and weapons` |
| 4 | 16 | `36DB:0ED7` | `, heat sinks, weapons and structure` |

The suffix completes the armor line: "`%s` uses his tech training to scavenge armor
[`<suffix>`] from the enemy 'Mechs." (`0xEFE` + suffix + `0xF28`). `maxC61D ≤ 1` prints
no suffix; `maxC61D > 4` reads past the table (open edge — economy-capped in practice).

#### 25.6.5 Armor top-up distribution (`0000:7281`, `7346`, `739B`)

- Wreck armor pool: slots `0xC-0x10` with `0x393C ≠ 0`: sum story bytes
  `0x7D·slot+0xC33C+0x11..0x1B` (armour) into `[BP-2]`, count into `[BP-8]` (`0000:7281`).
- If `maxC61D ≥ 4`, second sum over `+0x1C..0x23` (structure) (`0000:7346`).
- Per player slot (0-4, occupied): recoverable `[BP-0xA] = ([0x11·slot+C769] −
  [0x11·slot+C724])` capped at the wreck pool (`min(damage, pool)`, `0000:739B`), then
  location-cursor `[BP-0x26]` roams `0x23→0x1C` topping up armor bytes.
- Ammo replenish (`0000:7463`): per occupied slot, scan story props `0x33..0x55` for
  `0xA2` (expended); `1000:41ED(slot,loc) ≠ 0` → rewrite to `0x22`, decrement pool.
  A prior pass (`0000:7412`) counts `0x22`-valued props the same way.

#### 25.6.6 Scrap computation + credit award (`0000:75EC`, `0000:7691`)

```
total = 0
repeat [BP-8] (wreck count) times: total += (RNG() & 0x7F) + 0x5A   # 90..217 per roll
total *= [BP-4]                    # × actor SLOT index (verbatim — slot 0 yields 0; see note)
```

Print `0xF40` + number (`0000:3FA2` → `1000:8B23`) + `0xF65` (+ `s`/`0xF9E` if >1 wreck +
`.`/`0xFA0`), keywait, then dword `D370/D372 += total` (`CWD` + `ADD`/`ADC` —
`D370`/`D372` is the 32-bit credit balance, cf. the equip `SUB D370,1F4 / SBB D372,0`).

> ⚠️ The `× actor slot index` multiplier is verbatim from `0000:7614` (`IMUL [BP-4]`,
> where `[BP-4]` holds the slot number, not the value). Whether this is intentional
> (seniority weight) or a bug is open — a differential trace will settle it.

#### 25.6.7 Wreck→mech grant path (`0000:76A9`, entry → pilot loop `0000:7A00`)

`76A9` jumps straight to the pilot loop on entry: slots **1-7** (slot 0 skipped),
selecting `C614≠0xFF`, `C61C≠0`, **`C620 ≥ 8`** (unlinked/pilot-class — cf. P3
`C620 = 0x08` unlinked; exact band open). Per candidate: print name + `DS:0xFAE`, ask
`0000:3113(1)`:

- **YES**: print name + `DS:0xFFF` (inspecting), `1000:8AD6(0x78)`, random wreck cursor
  `(RNG&3)+(RNG&1)·12` (`0000:7AD6`), round-robin scan `0000:770A` for the next
  `0x393C≠0` slot (0-15, wrap; **clears the marker**, counts the rest into `[BP-0xC]`,
  `[BP-2]` = slot, −8 if ≥12) → skill gate (§25.6.3) →
  - pass: print actor name + `DS:0x101D` (via `1000:DA58` with wreck-type byte
    `[0x5418]:[BP-2]+0x323E`), find first free player story slot (`C724==0xFF`,
    `0000:786D`), **copy the wreck's full `0x7D` story bytes** into it, then write
    `[SI+C724]` = wreck type, `[SI+C79D]` = `[BP-0xE]`, `[0x11·E+C620]` = new slot
    (unit↔story link), `[D55E]` = 0 (`0x92` if type ≠ `0x4C`), `[C799]=[C79A]=1`,
    `C744=1` (and `C743=1` if unset) → `0000:79BE` → `79DB` → wrecks remain? end : done.
  - fail: format + print `DS:0x102F` ("No chance…", `0000:7965`).
- **NO** (`0000:79DB`): wrecks remain (`[BP-0xC]≠0`) → end silently; none remain →
  print `DS:0x104C` (exhaustion) + keywait → end (`0000:79FD` forces the pilot loop
  cursor to 9, exiting to `RETF`).

One `76A9` call processes **at most one wreck** (markers are per-call stack-local except
the cleared `0x393C`); the `1ABA` victory path calls it once, then `7AFB`.

#### 25.6.8 Pocket-looting + mech swap (`0000:7AFB`)

- Gate (`0DAB:096A..09C0`, ASM verified 2026-12-19): scan slots 4-11; `[BP-0xA]=1` if any
  slot has `393C[slot]!=0` **or** `393C[slot+12]` (`3954`) `!=0`; return if zero (no
  draws/credits). (`0x3954` = marker words 12..15 (`393C+0x18`); `C6EB` weapons flag
  literal mapping `C6EB+0x11*slot` = story[0][0x0B..0x71]+story[1][0x05] landed L-AI-3b2
  §20.3f, semantics OPEN.)
- Count `[BP-4]` = slots 4-11 with `3954 [393C+0x18] !=0`; also sets `[BP-0xC]` if any such
  slot has `C6EB[0x11*slot]!=0` (weapons-confiscated text).
- Cash: `total=0; loop exactly N=[BP-4] times (0 when N==0): total += (RNG() & 0xF) + 3`
  (`0DAB:09EE..0A06`); **floor 2** -> `total=max(total,2)` is reachable at N==0 (adds 2, no
  draw); format + print `0x1085`/`0x10B5`, dword `D370/D372 += total`, print `0x10C6`,
  keywait. Corrects old gencode note/do-while assumption.
- Swap (`0000:7C26`): loop slots, print `DS:0x10E5` ("drop yours…?"), Y/N `0000:3113`,
  execute via `0000:AAA6` (C-side `0DAB:0A7E..0B59` landed as `battle_loot_apply_swaps` +
  `battle_weapon_swap_15e6`; C625 both paths; see §20.3f; exact old-0000 labels superseded).
- **Live 2026-10-14** (victory, 1 mech destroyed + 6 humans fled, no grant Y/N):
  credits **57→57** — no pockets cash landed. Either the `7B1A` gate skipped
  (all-8-markers?) or the count came out empty; no `0x1085` cash line was shown on screen
  (only the scavenge line + return line). Pockets is conditional, not automatic.

#### 25.6.9 Loop control (end-to-end)

`0170` main loop → `1000:1ABA` (on victory; `DS:0x38FC` "After an invigorating scuffle…",
wreck scans over `0x393C` slots 12-23/12-15, outcome table `0x3936/3954/398B/39AA/39CA`,
per-unit `0000:71B2` calls in the `1000:2BFA` loop, per-unit `0000:71B2`-style `C61D`
loop at `1000:2BFA`→`71B2`, `C614/C61D/C620` pilot scan at `1000:2C66`, casualty sums at
`1000:2D2B`) → `0000:76A9` (once, `1000:2CFC`) → `0000:7AFB` (once, `1000:2D01`) →
`D335=0`, panel calls, `0x1A`-stride `D390→4024/4056` position restore + `397C/396C`
clear + `40AA=0x10` (`1000:2ECA`), `RETF` (`1000:2F16` = file `0x14C2C`; the trace ends
here — everything past it is static decode, unverified at runtime).

#### 25.6.10 Remaining unknowns

- `C743`/`C744`/`C61C`/`C620`-band/`C769`/`C6EB`/`C918`/`C91x` field semantics (only
  usage-derived); `0x3954` marker meaning; `0x393C` vs `0x406A` (display vs alive) usage split.
- 3 bars vs 7 skills: which bar (if any) is Tech; bar polarity (`C799==3` gate vs
  `-(v-3)` display formula); story `0x24/0x25` vs unit bars split.
- `maxC61D > 4` table overrun; scrap `× slot index` intent; pocket `[BP-4]` when zero
  (loop skipped, total 0 → floored to 2 — free 2 C-bills?); `0000:AAA6` swap writes;
  `0000:3113` key mapping; `1000:41ED`/`8AD6(0x78)`/`DA58`/`DA12`/`DA8E`/`8B23`/`3FA2` internals.
- Runtime differential (Track 3) still missing for all of the above.
>
> Adjacent outcome strings (same region, file `0x3D699–0x3DB7A`, inventoried 2026-10-13):
> Kurita double-agent variants, `Some/The enemy humans have fled!`, `You have eluded your
> enemies!` (×2 — overlaps the Flee handler, H3 scope), `Congratulations! You have won!` /
> `The crowd boos… You have lost.` (arena win/lose). Reachability per string still open.

#### 25.6.11 Post-combat traitor check (S1 — closed 2026-11-04, static)

**Assignment** (`fn11B8_0D58` tail, `11B8:0E04`–`0E2A` — i.e. inside every E9 recruit):
while `D332==0`, each new join rolls `RNG&1`; on hit: `D331` = recruit slot,
`D332`/`D333` = 1 (armed, latched — at most one traitor ever), `D330 = 0x1F`
(encounter mask tightens 0x7F→0x1F while the traitor is aboard: 4× encounter
rate — mechanical side effect). So the traitor is always a *joined* NPC (never
Jason/Rex — matches "Rex never betrays"), with ~50% per recruit until one hits.
Game-`E9` recruit sites (decrypted): ARENA(9), CLOTHES(2), HOSPITAL(6), JAIL(4),
REPAIR(5) — matching the walkthrough's hospital/jail counterspy locations (the
old "barracks/party" path list was raw-byte domain, corrected).

**Tell** (`fn1467_0002` pilot-assign UI, `1467:07D6`): if `D333≠0` and the selected
pilot slot == `D331`, print `DS:0x279D` *"Something about [NAME] makes you uneasy
about putting him in a 'Mech cockpit."* Binary tell (no counter — re-shows on
every selection while armed). Note: the walkthrough's *"something's not right"*
/ *"he's nervous"* are **paraphrases, not game strings** (no such bytes in the
EXE; the nervous-flavor lines in STORY_TEXT are uniform-related, S2).

**Resolution** (post-combat wrap-up in `fn183B_000A`, `183B:08A0`–`0CDB`), gated on
`[0x14A]≠0` (combat) **and** `D333≠0` **and** `[0x55FE]:0x374A≠0`:
- `C620[traitor]==8` (unlinked) → **observed/interrogation path** (`08FF`):
  `0x34E9` *"You watched …"* + name + `0x34F6/0x3510/0x3555` (*"the Dracos didn't
  shoot at him… Rex's interrogation, which involved fists…"*) + `0x358E`
  (*"double agent! You put an end to that situation…"*); unit positions cleared
  (`0xFFFF`).
- Else → **in-battle turn path** (`09AD`, per story slot with `C79D==D331`):
  name + `0x35D1` (*"tried to turn and fire on you!…"*) + `0x3610`
  (*"…involved destroying the Mech he was piloting"*).
- Cleanup (`183B:0Cxx`): `C614[traitor]=0xFF`, positions `0xFFFF`, `D333=0`,
  `D330=0x7F` (encounter rate restored).

**R1 CORRECTED 2026-11-07 (single-site Gate B; no Event A):** the
"D333-only" conclusion was wrong — confounded by a `374A` high byte both
times (only the low byte was ever PUT; natural drift leaves the word nonzero).
Clean re-test, word-exact (`D333=1`, `374A` word `0x0000`, natural linkage):
full round, **silent**, `D333` survives. Combined with Test 1 (`D333=0` →
silent) the requirement is **both flags** — exactly Gate B's gate. No separate
mid-round event exists: a file-wide search finds **exactly one** loader per
sabotage/turn string (`0x37B8/0x37FD` @`0C36/0C43`, `0x35D1` @`09C8`,
`0x34E9` @`08FF`), all inside Gate B. Every "sabotage" sighting was the 0BD4
no-match output at round wrap-ups (visually identical across firings — the
"repeatable" illusion); every "turn" sighting was the 09C8 match output.
Elude skips wrap-up → flags survive.
**R1b CLOSED (timing, not a separate clearer):** the "round-3 survival" read
was pre-ack — the epilogue runs on ack, so `D333=1` pre-ack / `0` post-ack is
the normal text-then-clear order.
**R2 OBSERVED 2026-11-06 (forced `09C8`-match — first-ever turn text):** fresh
GAME5: `C620[D331]=C620[2]=0x00` → slot 0, but natural `C79D[0]=0x00≠2`, so PUT
`C79D[0]=0x02` + `D333=1` + `374A=0x0001` at the encounter prompt (all verified
pre-BF and intact at tactical map). Round 1 printed the never-before-seen turn
text verbatim: *"Russ tried to turn and fire on you! He's a Kurita double
agent! Russ was able to stop him, but in the process he destroyed the Mech's
cockpit. He was able to eject in time, but the doublecrossing pilot didn't."*
Both names render "Russ": traitor name = `C614[D331]`, hero name =
`C614[[BP-0xE]]` with natural `C79E[0]=0x02` — same record (staging artifact;
naturally the hero would be the victim-slot pilot). Pre-ack read: `D333=1`
(text precedes the latch clear); post-ack: `D333=0` + `C724[0]=0xFF` —
epilogue runs **after** display+wait-key (`18BA:086A/0259`), confirming the
text-then-clear order and explaining all earlier "survival" reads. Round 2 with
`D333=0`: **quiet** (no Event A, no Gate B) — both require `D333`. Note
`C724[0]=0xFF` side effect (C4-block; `C724` is the S3 rubble/hands byte).
Name note: displayed saboteur varied across firings (Russ, then Northwest)
while `D331=2` stayed constant — the name follows the traitor record's current
occupant (Russ removed from the roster after the first resolution); exact
record↔pilot mapping OPEN. **Bug smell re-adjudicated 2026-11-07 (scan
tolerates FFFF by design):** the wrap-up scan loop (`11B8:059B`, verified in
`spice86dumpListing.asm`) EXPLICITLY handles wiped units — per slot it checks
`0x406A==0` (skip), then `X==-1` / `Y==-1`, and on `0xFFFF` writes
`[0x55E0]:[slot*2+0x406A]=0` (`11B8:05D2`) so all later passes skip the slot.
So the match epilogue's `0xFFFF` writes are *expected* input to the next
wrap-up, not a hang trigger — every continued battle in this whole
investigation confirms it. The `17BB` arrival-wait still has no observed
timeout, but no `FFFF` transit has ever been logged (guard armed, never
fired). The unpatched-session jam is therefore NOT the scan: call site and
target unknown (stack framing was uncertain; a very-long-but-finite transit
was never excluded — `RawY` was sampled only once). Leading hypothesis stays
input-path desync (mixed BDA + hub-port injection right before input died;
BDA pileup while the game polls the controller), with
turn-advance-to-wiped-unit as the alternate. Decisive if it reproduces:
`RawY` sampling during the freeze + the guard's caller log. Decisive natural
test still filed: Allocate the real traitor into a mech and win slowly (hard:
Allocate gate + wilderness).
**No-ANM verdict 2026-11-07 (user hypothesis tested, refuted):** full call
inventory of the Gate B tail shows no animation/video/disk call — only text
prints (`17D3:03F5`), map-FX marker writes via `11B8:27C9` (shared with combat
post-fire `1465:0B18/1B7F/1C6E`; 0x3F-entry coord table, same routine the
"cockpit destroyed" visual comes from), countdown-delay `18BA:086A` (3 executed
call sites total: boot `017D:3BC1`, combat `1650:1802`, here) + display-sync
`18BA:0259` (ubiquitous, dozens of `017D` callers), and the memory epilogue.
C11b's 16 ANM sites don't include `11B8:08A0–0CDB`. The game also does not end:
combat continued normally post-event (round 2 executed; Jason's unit absent via
the staged-linkage deployment effect, not combat). The "animation" is just the
standard map marker + text; the unpatched-session input jam is unexplained
(leading: input-path desync; turn-advance-to-wiped-unit alternate).
**Divide-and-conquer probes LANDED 2026-11-07 (hooked, not patched):**
new `BattleTechMcpTools/TraitorProbes.cs` wired into
`BattleTechOverrideSupplier` registers permissive entry-hooks
(`ForbidsInterpreterFallback=false` default → C# runs, interpreter continues
unchanged): `017D:17BB` (target + caller + live cursor), `11B8:000A`
(wrap-up entry: `014A/D333/D332/D331/374A`, byte reads), `18BA:086A` (epilogue
reached), `11B8:27C9` (map-FX args), `17D3:03F5` text prints (`0x3400–0x38FF` +
kill texts `0x3EE7/0x3EDE/0x41FC`, with string bytes) + a permissive `17BB`
`0xFFFF`-target guard (rewrites to live cursor, logs a warning). Enabled by
default (`UseCodeOverrideOption=true` unless `-u false`); console output via
injected `ILogger`. Live trace banked the full match flow on the pristine exe:
combat `1465/0FAE` transits (valid coords) → `35D1/3666/36A9` prints →
`27C9` FX (`marker=0x81 X=533 Y=49203`) → `086A` epilogue (`D333=1` pre-clear)
→ post-ack `D333=0`. No binary modification, no checksum games. `000A` fires
per round-wrap-up (seen at battle start *and* round 2 with `D333=0/374A=1` —
gate skips, quiet as predicted). Guard never triggered (all `17BB` targets
valid — consistent with the scan skipping wiped slots). No hang, input works
throughout; battle continued to a Rex-vs-mech endgame. Committed in
`BattleTechMcpTools/`.
**03F5 mapped 2026-11-07 (catch-all probe — combat bypasses it):** widened
the `17D3:03F5` probe to log every call. Result across a full boot + load +
battle + victory: 03F5 carries encounters, menus (`0x3A6F` menu strings,
`0x3A42` computer-moving line), scan UI (`0x121E` "'s", name slots), traitor
set (`0x35D1/0x3666/0x36A9`), epilogue syncs, wrap-up (`0x3954` return,
`0x32DA` C-Bills) — but **zero combat blow-by-blow**: two executed rounds with
visible on-screen hits/kills produced no `0x3EE7/0x3EDE/0x41FC`, no
Hit/Kill/Critical text through 03F5 at all. Conclusion: hit/kill
presentation uses a different path (candidates: `1465:12C7` post-fire entry,
`17D3:0281/0388` dialog setup/flush — both heavily called around prints).
Corollaries: (a) the micro-AX calls (`0/1/3/0x12`, empty text) are 03F5
subfunctions (cursor/mode control?), not strings; (b) name prints pass seg:off
on the STACK (`[0x1CC]/[0x1CA]` pushes) — the probe's AX-only read shows them
empty, fix = log `[SP+4]/[SP+6]` too; (c) the round-2 mass wipe mechanism is
still open (no kill text logged *anywhere* in 03F5). Next hooks: `1465:12C7` +
`0281/0388` with AX + stack args.
**03F5 convention CRACKED 2026-11-07 (stack-ID calls — combat never bypassed
it):** the `1465:12C7` + `0281/0388` hooks fired, and the catch-all habituated
the correction: combat blow-by-blow DOES go through `03F5` — with **AX=0 and
the string seg:off on the stack** (`[SP+4]=off, [SP+6]=seg`). Evidence, one
round: `1465:0CF7` → `12C7` (`AX=0x4314, DX=0x2A0F` struct ptr + 10 stack
words; static listing confirms `mov AX,0x4314 / mov DX,0x2A0F / push DX,AX +
10 words / push CS / call 12C7`) → `0FAE:1DC2` burst of 8 `03F5` calls
(`AX=0`, stack IDs `3E44/3E58` subject fragments, `2FE8` weapon table,
`3E9A/3EA9/3EB9/3ED6` object+result fragments incl. `Missed!/Hit!`) →
`03F5` with stack ID `41FC` (`Killed him!`, verbatim on screen as
`Hit! Killed him!`) → `27C9` kill FX (`marker=0x7E`). Dialog/menu calls use
the other convention (`AX=off`, stack identical — `AX==[SP+4]`, e.g.
`3D3A/3A42/3A6F`); traitor set unchanged (`35D1/3666/36A9` via `AX`).
The earlier "combat bypasses 03F5" verdict was a probe artifact (AX-only
filter). Probe fixed twice: first `AX==0` → read ID from stack, then (this
session) ALWAYS read `[SP+4]:[SP+6]` — `0FAE:20A1` proved AX can mismatch the
segment (`AX=0012` but text at `2A0F:0012`; `3858:0012` is CRT garbage).
`17BB` transit+guard merged (the dict `add()` overwrote the
transit logger — transit logging was silently dead since the guard landed).
Round flow this battle: R1 Med-Laser kill → match text → ack → `D333=0` →
`38E0` "humans have fled" → `38FC` scuffle victory, 0cr.
**Round-2 wipe CLOSED 2026-11-07 (group-flee, text understates):** unstaged
battle (1 Mech + 6 humans, `D333=0` so no match) ran R1 (quiet player side —
3 enemy `12C7` postfires vs Rex, "MachineGun…Hit Left Leg .Critical!",
armor copy untouched) → R2 menu → Rex Med-Laser+SRM4 vs STINGER ("…Hit
Left Arm .Critical!", `12C7 BX=C9B9`) → enemy counterattack destroys Rex's
mech (`.Critical!` → `0EC0`-region `2B6D` ".Mech is destroyed!" +
`2B81` ".Men eject!", crits bypass 15-armor) → `27C9 marker=0x81` →
**one** `38BC` "Some of the enemy humans have fled!" — yet all 6 humans
vanish (end state: Rex-on-foot unit 5 + STINGER only). So no single
unit-wipe path exists: kills resolve individually (`2B6D/2B81`), and the
morale event removes the whole human group while saying "some". The old
9→2 was kills + one group-flee, not a mass-kill routine. Exact group-removal
site (`1650:17D1` flee handler) unmapped — filed. Elude ("You have eluded
your enemies!") skips wrap-up, returns to pre-battle tile.
**Patch experiment INVALIDATED 2026-11-07 (never ran patched code):** the
rebooted emulator was still the original `UNBTECH.exe` (running process
verified via `/proc` cmdline; `UNBTECH_P1.exe` had been deleted before boot,
`Program.cs` already reverted) — the NOP'd pos-clear build never executed.
All "patched" observations are pristine-binary behavior, which is independently
valuable: match text → epilogue → `D333=0` → rounds execute → menus stay live
(input works) → NO HANG despite `FFFF` in unit-0 story pos. This refutes
FFFF-positions as the (sole) hang mechanism: the scan evidently skips wiped
slots (`0x406A=0`, written by the un-NOP'd part of the epilogue). The earlier
"root-caused" claim is withdrawn — stack-decode framing was uncertain, and the
unpatched jam's call site is unresolved; leading hypothesis reverts to
input-path desync (hub port-inject + BDA inject mixed just before input died;
BDA pileup while game polls controller) with the unguarded `17BB` wait as a
real-but-unproven-contributing risk. Lesson: verify the running binary (`/proc`
cmdline/md5) before attributing behavior to a patch. Staged `C79D[0]=2`
benched unit 0 from deployment (absent from every active roster both runs) —
linkage drives deployment; exact init rule OPEN (fresh-GAME5 `C620[2]=0x00` was
only verified pre-battle; the `0x08` read came from the earlier mangled
session). Round-2
mass wipe (9→2 units; kill texts outside the `03F5` probe filter — widen filter
next time) and elude-RNG fails noted, mechanism open.
**Background (two sabotage sites — Event A vs Gate B):**
staged `D333=1, 0x374A=1` on clean GAME5 (`D330-333=7f 02 01 00`, buff 15s at
slot+0x36) fired sabotage text round 1 with `D333` **surviving** (`01` after) —
and a *second*, visually identical text at the next round wrap-up **consumed**
the latch (`D333=0`, `D330=0x7F`). Superseded note: Event A was first observed
only with both flags set (natural GAME5 has `D333=0, 374A=0` and never fired in
6+ battles) — now closed by R1 above (D333-only). Template (DS=0x3858): `0x37B8` *"knew you were
suspicious of him, and he tried to"* + `0x37FD` *"he was riding in. He was a
Kurita double agent!"* + `0x37A9/0x37C7/0x3883/0x3891`
(*doublecrosser / sabotage / accidentally / stepped on him*). Observed with
Russ then Northwest as traitor, Jason as hero (*threw the doublecrosser out…
stepped on him*); traitor removed from roster after Event A. **Elude skips the
wrap-up** (flags unconsumed). Arm path: `fn0DAB_18E8` sets `0x374A=1` when
`D333≠0 && D331==wArg04-4 && wArg06≠0` after printing `DS:0x1222` (*looks very
suspicious*); clear at load `017D:354D`; file writers `C7 06 4A 37` at
`0x6DF6/0xA884/0x1029D` (1/1/1, plus clear at `0x694E`). `Allocate` gate is
`fn0800_4D57`: 9 bytes `ES:[0x7A4..0x7AC]` `0x80`-test (ES=[53C8]=1DE9 render segment; wired M5.3c `4a01e8d`; live GAME5 values 9d 9e 9f 3e 3c 26 3f 39 27 refusal)
(live `9d 9e 9f 3e 3c 26 3f 39 27` — pause + clear to `0x80`-free to open).
Cursor scale: 1 raw (`ES:0xA44B/D`, seg `[0x53C8]=0x1DE9`) = 1 tile.
Reload verified via `0x42` canary (GAME5 `md5 471b7840` unchanged, RAM-only).

**Gate B mapped end-to-end 2026-11-06 (r2 + live watchpoint):** the
post-combat check `fn183B_000A` `11B8:08A0` (file `0x14050`: `014A≠0` →
`D333≠0` → `[0x55FE]:0x374A≠0`, else jmp `0CDB`/file `0x1448B`) runs at **every
round wrap-up**, not just victory. `[BP-68]=D331`, `[BP-2]=C620[D331]`
(stride `0x11`): `==8` → **08FF interrogation** (file `0x140AF`: `0x34E9` *"You
watched…"* + name + `0x34F6/0x3510/0x3555` + `0x358E`, pos-clear `0xFFFF`);
else **09AD**: `SI=0x7D*[BP-2]`, if `C79D[slot]==D331` → name + `0x35D1`
(*"tried to turn and fire on you!"*) + `0x3610/0x3653` (or name2 +
`0x3666/0x36A9`, `C620=8`, pos-copy) → `0xC4`-cleanup; else **0BD4 no-match**:
`C79E=0xFF`, FX `27C9`, name + **`0x37B8/0x37FD`** + name2 + `0x3830/0x387A`
— the sabotage template again, **visually identical to Event A** (this is why
"repeatable sabotage" and the "silent gate" were the same text twice). All
paths converge on the epilogue (`0CA1/0CA6`, `C614[D331]=0xFF`, unit pos `0`,
`D333=0` @`0CD1`/file `0x14481`, `D330=0x7F`). Live proof: `MEMORY_WRITE`
watchpoint on story `D333` (linear `226339`) tripped with `CS:IP=11B8:0CDB`
— a few insns past the `0CD1` write (breakpoint latency note) — with no
visible screen change; dialog auto-continued to the tactical map on resume.
A full manual win earlier stayed "silent" for the same reason (0BD4 path, same
strings). The `09C8`-match (`0x35D1` turn) path has **never been observed**
(requires `C79D[slot]==D331` with the traitor still linked — OPEN, recipe R2).
Segments verified live (`[0x55D4]=[0x55FE]=[0x5412]=0x2A0F`, `w014A=1`).
Watchpoint recipe: `add_breakpoint(MEMORY_WRITE, 226339)` while paused,
resume, walk into battle, poll `/api/status` for `paused:true` + `CS:IP`,
then `read_disassembly`/`read_cpu_state` to identify the writer.
This matches the walkthrough beat-for-beat (turn in first battle, "resolve
itself", Rex's fists). **Unsupported in code:** single-copy character versions
(EXE-build archaeology, out of scope). Shop/NPC-service refusal while the agent
is aboard is now **supported via `D333`** (S7 bridge, 2026-11-05): `D333` is
read in GARAGE (`F7 27` silent entry block), HOSPITAL (`F7 27`, scorn text
dead), the shop path `fn0800_378D`, the status path `fn0DAB_18E8`, and AI
targeting `fn1631_03AB` (enemies spare the traitor's slot) — the walkthrough's
correlation stands, keyed on `D333`, not `D332`. (`D332` itself remains
write-only.)

#### 25.6.12 Training-entry written quiz — cracked (S3 gate, closed 2026-11-05)

The original game gates building entry on a written copy-protection quiz; our
binary has it neutered with a **one-byte patch**.

- **Gate (verified `0FDC:0041..0085`, corrected 2026-12-22):** `fn0FDC_0008` (the BLD
  loader itself) runs the quiz when building **index == 0** (TRAINING), `D320==0`, and
  `[0x5462]:0x3938 | [0x5464]:0x458C == 0`; it calls `fn1467_08A8` *before* loading the
  BLD. Nonzero return aborts entry (`[BP-8]=0 → jmp 01BC`, BLD never loads). The old
  "index ≠ 0" wording was inverted; asm is authoritative.
- **Quiz** (`fn1467_08A8`, strings `DS:0x27F2/0x286C/0x2886`): *"Before you can go
  on a training mission, you will have to pass the written quiz…"* → 3 questions
  (loop `[BP-0x0E]=0..2`), each a `RNG%10` pick from **10 mech parts** (deduped
  against previous picks). The "part image" is a 16×16 colored silhouette drawn by
  four `1F3D:031C` filled rectangles (fg 15, from coord tables `DS:0x28C4/0x28D8`),
  plus a `1F3D:01FB` mask strip; no separate image asset is loaded. Answer via menu
  `0x25` (20 rows, `DS:0x4DE2` names), checked against `DS:0x28EC` =
  `[2,4,5,7,8,10,18,15,0,16]`. Quiz runs before the TRAINING greeting; `D30C[1]` is
  not set by quiz pass (mission grading sets it later).
- **Fail path (dead in the cracked working EXE, live in the pristine original and in C
  default):** *"That was miserable. Study up before coming back here again."*
  (`0x2886`), `D320=0xFF` (entry cooldown — the main loop decrements it once per active
  spin; an idle spin is 11 vertical retraces via the `[bp-0x1A]` counter, so 255 spins
  ≈ 40 s idle, not 3.6 s; key presses force extra active spins, re-arming the quiz), return
  nonzero → entry denied and the world trigger re-arms. Re-entering TRAINING while
  `D320!=0` skips the quiz and TRAINING.BLD takes the state `14` branch: *"Greetings, cadet
  Youngblood.\rWe haven't prepared the training course for your next mission yet.  Come
  back later and we'll be ready for you."* (verified in real C/SDL play 2026-12-22; the
  earlier “dead text @0x1BEE post-STOP” note was wrong).
- **The crack** (unpacked file offset **`0x104DE`**; packed offset **`0xD2DE`**):
  byte **`0xEB`** (`JMP +5`, always skips the fail-mark `C7 46 EE 01 00` =
  `mov [BP-0x12],1`) where the original was **`0x74`** (`JZ +5`, skip only on
  correct answer). Same length, same displacement — minimal one-byte patch. Net
  effect: `[BP-0x12]` stays 0 forever, the quiz always "passes", the fail branch
  is unreachable. **Confirmed 2026-12-19 against pristine 1988 floppy archive**
  (Archive.org item `battletech-the-crescent-hawks-inception-1988-infocom-ms-dos`,
  zip md5 `d1b7d0a56276c5a3406cc25c8303d6c3`): clean packed `BTECH.EXE` has
  `0x74` at `0xD2DE` (sha256
  `615c7535dee64038c50aaa21a32012811e134bf0d743adf61ecd6b9d55034103`), its
  `exepack -d` output has `0x74` at `0x104DE` (sha256
  `544484085eb73bd8a1554c45ab0490014c6c0727ecd6221feffc6884528853e4`), and
  `$VERIFY.EXE` prints `GOOD` on the clean archive set. The single byte is the
  entire `+119` byte-sum delta of our asset set. (Live flip-back wrong-answer
  test remains optional, filed under T3.)
- OPEN S3 remainder (training proper — **closed 2026-11-05**, static): grading
  engine + mission advance + timer + invasion trigger all decoded below. Remnants:
  `C724==0x4C` letter-identity (inference + T3 recipe), `C61B/C61C` consumer
  mapping + strided-alias check, `458C` nonzero source, HOSPITAL `SET 05=FA`
  collision, `0xD310` byte/word alias audit; `0x1BEE` text is reachable on TRAINING
  entry while `D320!=0` (resolved 2026-12-22).
- **Mission dispatcher = game-`F3 idx=0`** (`fn0FDC_01C0:0311`: `target =
  WORD[D30C[idx]·2 + table]` via `05F7` — indirect, targets absolute file
  offsets; tables deliberately **overlap** their own tails so entries land
  mid-`F8` and render its operand bytes as text residue, e.g. state1→`0x0C17`
  renders `69 1C` then the string). Entry table @`0x219` (states 0..5 →
  briefings `0x229/0x40E/0x4F3(tired)/0x6F1/0x812/0x9AB`; 6+ reuse `0x9AB`),
  fail table @`0xAA4`, pass table @`0xFE0`, mech sub-table game-`F3 idx=2`
  @`0x117B` (`D30C[2]` mech: 0/1→`0x1181` "more firepower", 2 Chameleon→`0x121B`).
- **`D30C` training roles** (all byte-verified): `[0]` mission index, `[1]` pass
  flag (set only by grading code), `[2]` mech choice (`SET 02=0/1/2` from menu
  `0x25` Locust/Wasp/Chameleon), `[3]` fail count (`ADD 03 01` on fail path),
  `[4]` invasion flag (→ raid branch), `[5]` Jenner-crush skip (`D311`).
- **Routing prelude** @`0xA89` (after mech select): `F5 01` launches the mission
  (case `0x01` tail `1CD3:015F`: `1732(0)` stream read + `fn0FDC_0629(D30C[0])`);
  `SET 14=FF`; **`F7 04→0x171F`** (invasion set → skip to raid); `FA 00`;
  **`F7 01→0x0FDB`** (pass → skip fail-count + fail table, land mid-`F8` at
  `0xFDA` → `SET 03=00` → pass table); else `ADD 03+=1` → fail table.
- **Grading engine = `fn0FDC_0629`** (Reko; Ghidra `FUN_17dc_0629` corroborates
  the 10-case switch; Ghidra-confirmed direct caller `0x1b0af`=`FUN_19b8_152f`
  = `fn11B8_152F` passing 9; BLD-driven `0629(D30C[0])` at `1CD3:015F` and
  `0629(8)` at `1CD3:1082` invisible to Ghidra — interpreted calls). Grading
  switch @`0BF2` (`D30D=0` first): **arg0→`0C18` timed** — `C724==0x4C` gets
  −50 ticks, pass iff corner-reached (`[BP-2]≠0`) **and** ticks (`[BP-0x14]`,
  +1/iter +`32AE>>3`) < `0xD7` (215); **arg1→`0C45` rubble** — tile restored,
  pass iff `C724≠0x4C`; **arg2..7→`0C80`** (`C724==0xFF` fail, `3992` gate,
  and for arg>4: **`C61B/C61C += RNG&1`** each — coin-flip +0/1, gated when the
  signed value < 4); arg8/9 no grade. **Correction (M4.1 audit):** "timed/rubble/
  gunnery missions have no stat writes" is wrong — arg1 writes `C61C`; args>4
  increment `C61B/C61C` via `RNG&1`; "combat-mission wins feed `C61B/C61C`" is
  wrong (random coin flips); args2..7 pass iff `C724[0]!=0xFF && [3992]==0`;
  `D30C[3]` fail count is consumed/clamped 0..6 by `0D49`.
- **Hands check** = arg-1 `C724≠0x4C` gate: fail text `0xC17` *"should have
  chosen a 'Mech with hands"*, pass text `0x10B3` *"wisely chose … hands"*.
  `C724==0x4C` reads as **INFERENCE**: `0x4C`='L'=Locust (fastest → timed bonus,
  handless → rubble fail — exactly the briefing trade-off). Writer unmapped
  statically (packed EXE); **T3 recipe**: pick each mech, break after `F5 01`,
  dump `[545C]:0C724`.
- **Invasion trigger**: setups for args 6/7 arm word `[3772]` (arg6: 50% RNG,
  arg7: always); grading @`0CFA`: `3772≠0` → **`D310=1`** (`+D311=1` unless
  `C724==0xFF`), clear `3772`. Next entry: `F7 04` → raid branch @`0x1727`
  (*"lightning raid…"*, `F7 05→0x1836` crush-skip via `D311`, `EA 09 01`,
  escapes) ending `SET 24=3F` (`D330=0x3F` encounter surge) + STOP. So the
  "6th/7th visit" variability = the arg-6 coin flip after `D30C[0]` counts
  past 5 (pass epilogues `F8→0x1C66` render residue then `ADD [0]+=1` +
  `F5 03` exit; fail epilogues `F8→0x1C69` skip the ADD → retry same mission).
- **Tired gate**: `D30C[0]=2` entry → tired text + `F7 13→0x05B6` (rested →
  mission-3 briefing) else `F8→0x1C69` blocked, no advance. Flag set only by
  BARRACKS sleep (`ADD 13 01`, no clearer found → one-time gate; verify live).
- **Arming/initial (corrected 2026-12-22):** `fn0800_4DC7` zeroes all 0x64 `D30C` bytes
  on new game (`D320=0` → quiz armed). The quiz gate requires `(3938|458C)==0`: normal
  play **clears `3938=0` at `0800:5126`** before the key check, and `458C=0` (clear site
  `0800:51E0`; nonzero writer statically OPEN), so the quiz is armed on a normal new
  game. `3938=1` belongs only to the attract/demo path (`0800:51F9`, scripted-input /
  `DEMOFILE` replay), not normal play. C default models pristine (`3938=458C=0`);
  `--quiz-cracked` models the local patched EXE.
- **F9/F3 base closed** (SX1 family): `F8` absolute; `F9`/`F3` WORD-indirect
  absolute via `05F7` — verified by all six `F3 idx=0` tables resolving to
  coherent texts.
- **C implementation (slice 1B `737b084`, 2026-12-22):** `training.c/.h` implements
  `1467:08A8` (gate index0/D320/(3938|458C), BTSTATS.CMP background, 3 dedup `RNG%10`
  picks, 16×16 silhouette via four `031C` rects + `01FB` mask from `DS:28C4/28D8`, menu
  `0x25` 20 answers, `DS:28EC`, pristine fail/`--quiz-cracked` pass), integrated with
  `loop_world_prompt_answer` before TRAINING.BLD load; persistent new-game `BldState`
  carried into staged BLD sessions and synced back (`new_game_session_in/out`).
  TRAINING.BLD opening through `F5 01` verified in real SDL user play (greeting Yes/No,
  decline branch, briefing `F2`/`FB`, mech menu default 0, Wasp selection, mission fail
  text); `0FDC:0629` mission engine body later landed M4.1 (`e03ac64`, group 52;
  see the M4.1 landing block below).
- **Correction:** *"We haven't prepared…"* (`0x1BEE`) is reachable on TRAINING.BLD entry
  while `D320!=0` (the quiz-fail cooldown branch), not dead/post-STOP; HOSPITAL `SET 05=FA` collides with
  TRAINING `F7 05` (same global array → a hospital visit would skip the
  Jenner crush; intent OPEN). **`0xD310` resolved M3.1 `5ff15cd`:** `D310` is the byte
  alias `D30C[4]` (invasion flag), only EXE writer `0FDC:0629` mission grading (`r2 0x8ABE`)
  when `[3772]` armed (`D311=1` if `C724!=0xFF`); the old "world map active flag" label was
  wrong (8 byte-readers `es:[0D310]`, no word access located).

**M4.1 `fn0FDC_0629` mission engine — full audit (2026-12-23 read-only):** module base
`0FDC` file `0xB1C0` (`0FDC:0629` file `0xB7E9`, prologue `55 8B EC B8 24 00 9A DC 2F 7F 18`);
callers `1CD3:017C` (file `0x182AC`, case 0x01 tail, arg `(s8)D30C[0]`), `1CD3:10E2` (arena,
arg 8), `11B8:15D0` (arg 9). `0629` **sets up the mission, runs the world-map inner loop and
grades at the end** (not grade-only). Jump table `0FDC:086F` file `0xBA2F`:
0→0650, 1→0678, 2→06F8, 3→074D, 4→0765, 5/6/7→0770, 8→07F7, 9→0814, >9→0883.
- **Per-arg setup/loop:** arg0 timed walk (`[bp-14]++`, `+32AE>>3`, SE corner gate X≥0xC78/
  Y≥0xC07C → *"You've made it to the southeast corner… get back to the training center!"*;
  Locust `C724==0x4C` gives −50 ticks; pass iff corner reached && ticks <0xD7 (215)).
  arg1 rubble: 1 raw RNG draw `&7` selects `DS:0x1632` X table / `DS:0x163A` Y table
  (files `0x3B7E2/0x3B7EA`), saves tile byte `[5470]:101D[idx]` and writes 0x50; target
  X∈{X-1,X}, Y==Y+1; Locust (`C724==0x4C`) prints `DS:0x14EF` no-hands text and never
  restores tile (fail); Wasp/Chameleon prints `DS:0x152A`, restores tile (pass).
  arg2: `0D49(0,1)` + clears slots `C93D/C93C`, `C918[0x27..0x30]`, `C94A/C949`, then
  `183B:000A(1)` + `134B`. arg3: **1 raw RNG `&3`+3** → `0D49(3..6,0)`, `183B:000A(1)`.
  args4..7: `arg4` sets `[5472]:0090=1`; arg6 **1 RNG `&1`** arms `[5474]:3772` (arg7 arms
  unconditionally); if 3772 nonzero fill tile/cells `0xFF0..0xFFF` in `101D` window with
  0x40; `0D49(0,arg-3)`; `183B:000A(1)`; `134B`; clear `0090`. arg8: `0D49(0,0x81)` +
  `183B:000A(2)` and forced immediate grade (no inner loop). arg9: clears `398E=1`, redraws
  1314/18EF/051B/06C3, 4-slot selection loop using `[547A]:014A`, cursor `Y==0x702D`,
  X=`0xD14+i*4`; three selections (`[bp-24]`) → `48B7(0,0)` + grade; `11B8:16B2` per pick.
- **Common gate/loop (`0x0883..0x0BF2`):** `[bp-10]=3772`; if not grading, gate inside
  cursor region `A44B > 0xC3C` and `A44D ∈ [0xC049..0xC04F]` (`0xC3C`/`0xC049`/`0xC04F` tests); completing mission sets
  `[bp-2]=1`; `0x0E` gate-warning text `DS:0x146B` *"Don't come back here until you complete
  your mission!"* once. Key path via `1F3D:002F/0259`, `1E56:0D1D`, `0800:2A2B` drain,
  `0800:231D`, `0800:218F`; no-key path waits 1 retrace and decrements idle counter `[bp-1E]`
  to force redraw `240B/24C2` (counter `0x5802` &3), `18EF`, `051B`, `06C3`.
- **Grading switch (`0x0BF2..0x0D1D`):** first clears **`D30D` = `D30C[1]` pass flag**.
  arg0: Locust −0x32 ticks, pass iff `[bp-2]!=0 && ticks <0xD7`; restore `[5470]:200A`.
  arg1: restore `[5470]:101D[idx]`; pass iff `C724[0]!=0x4C`; **`C61C` (`C614+8`) +=1 when
  <3** (fail-count/stat write!). args2..7: pass iff **`C724[0]!=0xFF && [547C]:3992==0`**;
  if arg>4, **`C61B` (+7) and `C61C` (+8) each += `RNG&1` when signed value <4** (0–2 draws);
  if `3772!=0`: `D30C[4] (D310)=1`, and if mech!=FF `D30C[5] (D311)=1`, then `3772=0`.
  arg8/9/other: no grading case (epilogue only; args>9 hang in loop). Epilogue clears
  `[5476]:398E`, optionally calls `0FDC:1D30([5480]:3FF8)` if `[547E]:4594!=0`.
- **`0D49(a,b)` spawn setup:** clears 24 entries `393C=0,406A=0,4036=FFFF,4004=FFFF`; `a<0x80`
  sets 406A[0]=1 else 4072=1; `b&0x80` bit7 branch; `b&=0x7F` (forced 4 if 3772);
  first group i<b uses story copy to `story[4+i]`, fail-count `D30C[3]` clamp 0..6,
  table `DS:0x165A` `{0,1,3,5,10,14,20}` subtractions, N=`D30F` 5/3 draw crit bytes for
  count>4/>5, display arrays `D56A/40A6/226/392C/3978/4082/401C/404E/40A7/D56B/22A/22C/
  392D/3979/401E/4050`, unit records slot `8+i` with byte+0xC=i+4. Reserve group `a!=0`:
  limit `min((a&0x7F)+8,0x10)` slots with byte0=0/+0xC=i+4, `D566[i]=FE`, `40A2=1C`,
  `216/218=2E0/2FE8`, `3928/3974=6`, `407A=1`, `4014/4046=DS:1642/164E + bp-10/bp-14`,
  6 RNG draws for bytes +4..+9, `19DD` for byte+1 and `+0xF=10*byte1`, 1 draw `%14` for +0xB.
  `0D49(0,0x81)` special spawn; `0D49` can OOB beyond shipped 8-story/16-unit arrays (OPEN).
  `19F3` draws `RNG&7` until <=5 (rejection RNG), returns +1; `19DD` = 19F3+19F3.
  `134B`: if `C620[0]!=8`, cursor=4004[0]/4036[0]+2 with 0x80→+0xF80 wrap; else cursor=
  400C[4]/403E[4]; then 1314/18EF/051B/06C3.
- **TRAINING.BLD routing after `F5 01` (payload 0xA87; payload offset = file-2):**
  `0xA89 state[20]=FF; 0xA8C FE04/FD/FE03/FD; 0xA92 F7 04→0x171F` (invasion/raid) else
  `0xA9B F7 01→0x0FDB` (pass) else `0xA9F ADD 03+=1` → fail table 0xAA4
  `{0AB4,0C17,0C91,0DB8,0EBA,0F44,0F44,0F44}`; pass table 0xFE0
  `{0FF0,10B3,1142,1318,13E8,167D,167D,167D}`; pass epilogue `0x1C66` increments `state[0]`
  then `0x1C69`; fail `0x1C69` retries same mission. Briefing table 0x219
  `{229,40E,4F3,6F1,812,9AB,9AB,9AB}`; mech menu at 0xA3F (Locust leaves state[2]
  uncleared; Wasp/Chameleon set 1/2). Raid 0x171F texts + `EA 09 01` (48B7(9,1)) + `SET 24=3F`
  (D330=3F) + exit at 0x1BE3. **Correction (M4.3c `aa0e07d`):** `F4 0D 00` + `F5 0C` at 0x1BE6
  are the leave path after `F8` 0x1C63, not the raid path.
- **Corrections:** §25.6.12 claim "timed/rubble/gunnery missions have no stat writes" is wrong
  (arg1 writes C61C; arg>4 increments C61B/C61C via RNG&1 gated <4); "combat-mission wins
  feed C61B/C61C" is wrong (random coin flips); pass condition for args2..7 is
  `C724[0]!=FF && [3992]==0`; D30C[3] fail count is consumed/clamped by 0D49.
- **M4.1 implementation plan:** new `mission.c/.h` (`MissionHost` callbacks for RNG/key/drain/
  move/refresh/scene_setup/398E/reload; `Mission` state; `mission_begin/step/grade/spawn/
  place_cursor`); `bld.c` F5 case 0x01 calls it and yields until done; `loop.c` runs
  mission_step with real world/key host; exact RNG draws per arg and 19F3 rejection; unit
  tests + independent Python reference + BLD script test. OPEN/HARNESS: 183B:000A/48B7 body
  and RNG, 3992 source, 32AE/398E/3772/0090 roles, arg9 geometry/third pick, OOB guards,
  display-array semantics, post-raid Citadel BLD, IVT/458C.

**M4.1 `0FDC:0629` mission engine + TRAINING routing landed (2026-12-24, `e03ac64`,
group 52):** new `mission.c/.h`:
- **APIs:** `MissionHost` callbacks (`rng`, `key_ready/read/normalize/drain/dispatch/move`,
  `wait_key`, `wait_frame`, `draw` (`1314/18EF/051B/06C3/240B/24C2/086A`), `clear_text`,
  `print_ds`, `window/window_clear/frame`, `action` `48B7`, `scene_setup` `183B:000A`,
  `unit_draw` `11B8:16B2`, `terrain_32ae`, `flag_3992`, `once_4594`, `arg_3ff8`, `reload`
  `0FDC:1D30`, `get/set_398e`); `Mission` state with original stack locals (`-14` ticks,
  `-2` done, `-0E` gate warned, `-10` invasion, `-12` have-key, `-1E` idle, `-1C` sel,
  `-24` picks, `-18` saved tile/200A, `-22` table idx, `-4` tile idx) and `0D49` display
  arrays/audit counters; `mission_begin/step/grade/spawn/place_cursor`,
  `mission_roll_19f3/19dd`, `mission_training_route`, `mission_mech_template/140e`,
  embedded DS tables/text.
- **`bld.c/.h`:** `BldLink.mission` callback; F5 case `0x01` tail calls it with
  `(s8)D30C[0]` and returns wait for resumable walks. No hook keeps the old
  `BLD_UI_0FDC_0629` request and all pinned replay text/traces unchanged.
- **`loop.c/.h`:** real host wiring `loop_mission_*`, `loop_mission_stage`,
  `loop_mission_set_enabled` (off default for HARNESS; `loop_run` enables),
  `loop_mission_step` interleaved with `phase_bld`, key queue, world cursor movement,
  render refresh, staged host bytes.
- **Verified bytes:** prologue/file `0xB7E9`, jump table `0FDC:086F` file `0xBA2F` =
  `0650 0678 06F8 074D 0765 0770 0770 0770 07F7 0814`; `DS:1632/163A` spawn anchors,
  `DS:1642/164E` display offsets, `DS:165A` `{0,1,3,5,10,14,20}`, `DS:13E2` far-pointer
  table stride **4** (not 2), `DS:140E`, all ten mission text strings, mech records `2965`
  file `0x2B280` records `0x2F0/36D/3EA/467/4E4/561/5DE/65B`; `C918`=story[4], `C995`=story[5].
- **RNG sequences verified:** `19F3` = `RNG&7` until `<=5`, return +1; `19DD` = two
  `19F3`. `0D49` non-reserve: 2 draws (`(r&7)+C65`, `(r&7)+C059`); b bit7 then overrides
  to `D10/7024`; `state[0]==2` overrides X to `C72`. Reserve setup (a bit7): x draw,
  coin draw, optional x redraw, y draw, `19DD` mech index, optional extra draw room-active;
  per reserve unit 6 draws `C618..C61D`, `19DD`, one draw `%14`. First group per unit: no
  draws; `D30F>4` → 5 crit draws; `D30F>5` → 3 more (`0x69`,`0x6B`,`0x6A` order).
  `0629`: arg3 1 draw `&3 +3`; arg6 1 coin draw; arg1 1 draw `&7`; arg0/arg9 0 (arg9 spawn
  every `0x50` frames = `0D49(0,0x88)` 2+8×9=74 default draws). Grading args5–7 0–2 coin
  draws; args2–7 no draws for D310/D311.
- **TRAINING routing verified from payload bytes:** `0xA87 F5 01`, `0xA89 F4 14 FF`,
  `0xA8C FE 04 FD FE 03 FD`, `0xA92 F7 04 1F 17`, `0xA96 FE 06 FD FA 00`, `0xA9B F7 01 DB 0F`,
  `0xA9F F1 03 01`, `0xAA2 F3 00`; fail table `0xAA4`, pass `0xFE0`, briefing `0x219`,
  mech menu `0xA3F`/table `0xA72` (`0A78/0A7E/0A84/02F4`), raid `0x171F`, pass epilogue
  `0x1C66 F1 00 01`, fail epilogue `0x1C69`. `state[1]` = mission pass flag (`D30D`);
  pass clears `state[3]` at `0xFDB`, fail increments it at `0xA9F`; `state[0]` increments
  only on pass epilogue. `state[2]`: Locust leaves untouched, Wasp sets 1, Chameleon 2.
  (JSON opcode-name annotations are shifted +2 vs real opcode bytes; verified from
  decrypted payload + Reko ASM.)
- **Tests/real play:** group 52 `selftest_mission` (**52 OK** data/no-data, 45 skips
  no-data); all 51 prior groups/26 BLD pins unchanged; corrected fresh pins
  `DE4150AE`/`89554320`/`96CB3402`/`7DF2D70B`. Real SDL (`--new-game --quiz-cracked`):
  corrected-map Training route →
  Training Center prompt → Return/Yes → 8×Return quiz → arg0 mission (`ip=A89`), 74R+11D
  reached `0C78/C07C` (`done=1`, ticks 127), 59L+45U back `0C3D/C04F` → gate graded
  **`MISSION DONE arg=0 ticks=201 pass=1`**, BLD resumed at `0x1C6B` (pass epilogue);
  final frame SHA-256 identical to clean build.
- **HARNESS/OPEN:** `183B:000A`/`0800:48B7`/`11B8:16B2` bodies + RNG recorded as host
  counters; `3992` source, `32AE`/`398E`/`3772`/`0090` deeper roles staged host bytes;
  interactive blocking `1F3D:0259` waits non-blocking HARNESS; `1E56:0D1D` ASCII alias
  normalization not ported; building trigger during mission suppressed (interaction OPEN);
  arg9 geometry beyond verified X/Y tests; display-array aliasing semantics; OOB past
  shipped 8-story/16-unit arrays guarded C; post-raid Citadel BLD; IVT/458C. Gates: make/
  CMake 0 warnings, ASan/UBSan/LSan clean, `combat_diff` 209/209, `ai_diff` OK, full-loop
  strict 0/10, ledger 0/4, live shots 141/141 (4 notes/7 controls), fixture/BLD tools green.

**E9 operand = specialty preset (S1 follow-up, 2026-11-04).** `fn11B8_0D58` takes
the game-`E9` operand at `[BP+6]` and writes `C618[slot·0x11 + handler] = 3`
(`11B8:0D58` body) — with handler ∈ {2 ARENA, 4 JAIL, 5 REPAIR, 6 HOSPITAL,
9 CLOTHES} per BLD, i.e. record bytes +6 (Rifle), +8 (Piloting), +9 (Tech),
+10 (Medical), +13 (armour type!) set to 3; handler `== 4` additionally halves
hp (`C623 −= attr×2` — the beaten-up jail recruit). Recruits are otherwise fully
random (ID counter `D456`, 3× `19DD` stats, `RNG&1` items). So the operand picks
the recruit's *specialty*, not identity. Caveats: segment aliasing for the
`C618` write array unconfirmed; per-handler skill semantics (esp. 9→armour-type)
need a live recruit-and-dump to verify.

---

#### 25.6.13 Post-combat wrap-up armor/structure restoration (`0728:0002`, A7 spec)

Verified static decode of `0728:0002` (same routine as Reko `0DAB:0002`, full body in
`reko/segments/UNBTECH_0DAB.asm`). Ported to `btech-c` `battle_wrap_up` (2026-12-17, `v13_wrap_up`
selftest). Caller `183B:114A-1173` scans records 0–7 and calls it on the **first** record with
`C614[0] != 0xFF` and record byte `+0x09 > 0`, then breaks; `183B:1251/125A` calls
`0DAB:094B`, sets `D335=0`, and `183B:141A+` afterwards restores positions, clears markers
(`397C/396C=FF`, `40AA=0x10`). `0DAB:0002` contains **no** heat reset and **no** `D330`
write (old doc attributions corrected); `D330=0x7F` belongs only to traitor cleanup `183B:0CA1`.

- **Prologue** (`001D-004E`): scan `C614` records 0–7 (stride `0x11`), skip status `0xFF`; signed
  max Tech at record `+0x09` (`C61D`), strict `>` (`jge` skips) — stores max in `[BP-6]` and record
  index in `[BP-4]` (initialized 0, so record 0 keeps holder 0).
- **Armor pool + distribution** (`00C7-018D`): pool = sum of current armor `+0x11..+0x1B` over
  **enemy slots 12–15** whose combat-state marker `[0x393C + slot*2] != 0` (story slots 4–7 via
  `0x7D·slot + 0xC33C`); `[BP-8]` counts marked wrecks. Then for locations descending
  `0x1B..0x11` and party slots `0..3` (occupied = story slot byte0 at `C724+slot*0x7D != 0xFF`),
  `need = max[0x45+loc] - current[loc]` (max record `+0x56..+0x60`), skip if 0, clamp signed
  against pool, `pool -= need`, `current[loc] += need`.
- **Structure** (`0196-0257`): only if max Tech >= 4 (signed). Fresh pool = sum of marked enemies'
  current structure `+0x1C..+0x23`; mirror distribution over locations `0x23..0x1C` using max
  record `+0x61..+0x68`.
- **Tech >= 2** (`0259-031F`): tally `0x22` bytes in crit bands `0x33..0x55` of marked enemy
  story slots 4–7 (`[0x3954 + i*2]` is the same marker array: `0x3954 = 0x393C + 12*2`). Then for
  party slots 0–3 (occupied), every `0xA2` byte at crit offsets `0x33..0x55` is rewritten to
  `0x22` iff probe `183B:273D(slot, crit_offset)` returns nonzero; probe maps crit offset to
  structure loc via thresholds `0x3A/0x41/0x48/0x4F/0x51/0x53/0x55` → `0x1C..0x23` and returns 1
  when story byte `+0x7B == 0xC8`, else the current structure byte at that loc (nonzero = pass).
  **Quirk:** the enemy `0x22` tally is decremented on each repair but never checked as a gate.
- **Tech >= 3** (`031F-042A`): clear a 16-byte count table at `SS:[BP-0x24]` (original indexes
  `0x10..0x20`, 17 values — index `0x20` is outside the cleared 16 bytes; C port zero-initializes
  all). Count clean enemy crit bytes `0x10..0x20` in marked wrecks' bands `0x33..0x55` (story
  slots 4–7). Then for party slots 0–3 (occupied), crit bytes with bit `0x80` set and
  `val = byte & 0x7F` in `0x10..0x20`, if `counts[val] != 0` and probe `183B:273D` passes: clear
  bit `0x80` (`byte &= 0x7F`) and `counts[val]--`.
- **Scrap** (`042A-04F3`): runs only if wrecks (`[BP-8]`) != 0 **and** max-Tech holder index
  `[BP-4]` != 0 (a record-0 holder skips — original quirk). For each wreck draw `RNG()` (raw
  `19FC:0BC0`), `sum += (draw & 0x7F) + 0x5A` (90), 16-bit wrap; `total = (u16)(holder * sum)`;
  sign-extend `total` (`cwd`) and add to credits `D370:D372` (`add/adc`). `DS:0xF40`/`0xF65`/
  `0xF9E`/`0xFA0` text formatting calls are presentation-side (omitted in C).

## 26. TERRAIN / MOVEMENT EFFECTS IN COMBAT (summary)

BattleTech tabletop is terrain-heavy; this game implements only **part** of it. Verified 2026-09-28,
corrected 2026-12-17 after tracing the `0x32C6`/`3506` writers (they are order queues, not terrain):

| Terrain effect (tabletop) | In this game? | Evidence |
|---------------------------|---------------|----------|
| **Terrain → to-hit modifier** (cover/woods) | ❌ **no terrain TN term** | To-hit uses attacker movement mode (`0x32C6` order byte0 +1) + target movement count (`0x2D1A` table) — §6.2; the old "terrain" labels were a misread of the order-queue mode byte. The only terrain-like table (`0x7AD` tile property) is passability/LoS. |
| **Terrain → movement blocking** | ✅ **yes** | passability `prop < t0150` (per-scene gate); `fn1631_0006` — [§world-map §7a, B6] |
| **Terrain → movement cost (MP per terrain)** | ✅ **none — label was wrong** (C9 closed 2026-11-04: all `0x32C6` readers are order queues — TN/movement-mode `+1` at `1631:0D01`/`1AE8:02E0`, `0xFF` order-empty gates at `183B:0708/1E04`/`1AE8:0F08`, path scan at `183B:19B6`; MP decrements are fixed step costs (`183B_1BDD`), heat (`183B_23F2`), armour-halving — never terrain-derived) |
| **Terrain → heat** | ❌ **no terrain term** | `wLoc06` starts at `(s8)order_mode+1` (order queue byte0 at `0x32C6`/`0x3506`: stationary 0, walk 1, run 2, jump 3; jump & move count >3 uses count), added to the heat penalty in end-of-round `0FAE:0C63` (§24.2); no separate water-cooling mechanic |
| **Attacker movement → to-hit** | ✅ **yes** | Stationary `0xFF` +0, Walk `0x00` +1, Run `0x01` +2, Jump `0x02` +3 (`order byte0 + 1`, §6.2) |
| **Target movement → to-hit** | ✅ **yes** | `0x2D1A[target moved steps 0..12]` = `00 00 00 01 01 02 02 03 03 03 04 04 04` (§6.2) |
| **Elevation / partial cover / water depth** | ❌ no model found | |

**Bottom line:** terrain only affects **whether you can enter a tile / LoS** (`0x7AD` property vs
`t0150`); combat to-hit uses the classic **attacker movement mode** and **target movement step**
modifiers, and the heat base uses the attacker's movement mode (jump scaling with move count).
There is no per-terrain movement-point cost and no separate water-cooling mechanic.

---

## 27. PHYSICAL / MELEE / CLOSE COMBAT (summary)

What the classic tabletop physical-attack rules look like in this game (verified 2026-09-28 against
the 33-entry weapon table at file `0x3D088` and the combat code):

| Tabletop rule | In this game? | Evidence |
|---------------|---------------|----------|
| **Hand-to-hand / melee weapons** | ✅ **yes** (personal scale) | weapon table entries **0–6**: `Cudgel, Knife, Sword, VibroBlade, Shortbow, Longbow, Crossbow`, skill class `0 = B&Blades`. Used by **infantry/personal** combat (§23) |
| **Mech Kick** | ✅ **yes** | weapon **#32 `Kick`** (skill `4 = Kick`); menu action "Kick"; **TN override = 3** (`cmp [BP-0x48],0x20`, `1000:4822`); AI uses it as the special `[BP-0x48]=0x20` (`1000:460C`). **Damage = the attacker mech's tonnage ÷ 5** (see below) |
| **Punch / Club / Charge** | ❌ **no** | no weapon-table entries and no code paths found |
| **Death From Above (DFA)** — jump onto a mech | ❌ **no** | "Jump" is only a **movement mode** (menu / Walk·Run·Jump); no landing-on-a-unit damage code found |
| **Tiles taking fire / area effect** | ❌ no area/fire-on-tile mechanic found | damage is per-target only |
| **Inferno** | ✅ resolved | weapon **#11 `Inferno`** (`+0x0B=0xFF` sentinel): firing it **forces 0 damage** and sets the target's **heat-surge counter `0xD576` = 3** (`1000:50E7`) — i.e. **+6 heat penalty per round for 3 rounds (+18 total)**, no HP damage (see below) |
| **Infantry close combat** | ✅ **yes** | personal weapons + the burst/damage model in §23 |

#### 27.1 Kick damage — `1000:4F10`–`4F55` (verified 2026-09-29, WIP C10)

`Kick`'s static table damage byte is **0**; the real value is written into the table at runtime so the
generic damage path can read it:

```
CMP  [BP-0x48], 0x20          ; weapon index == Kick?
JNZ  skip
; pick the mech struct base by the acting unit's slot:
if   [BP-0x2] <  4  ->  AX = ES:[0xC734 + 0x7D*unit]   ; player mech struct +0x10
else                ->  AX = ES:[0xC34C + 0x7D*unit]   ; enemy  mech struct +0x10
CX = 5; CWD; IDIV CX          ; AX = tonnage / 5
AL = AX
ES = [0x5652]
ES:[0x3103] = AL              ; 0x3103 = Kick record (0x2ED8 + 32*0x11) + 0x0B  = its damage byte
```

- `0xC724`/`0xC33C` are the player/enemy mech-struct bases; `+0x10` is the **tonnage** byte
  (mech data format, [`formats/memory-map.md`](formats/memory-map.md) §5/§"Mech Data").
- So a 20-ton Locust kicks for 4, a 55-ton mech for 11 — classic tabletop `tonnage ÷ 5`.

#### 27.2 Inferno — `1000:50DA` (verified 2026-09-29, WIP C10)

```
CMP  [BP-0x48], 0x0B          ; weapon index == Inferno?
JNZ  0x50F5
BX = [BP-0xC]                 ; target unit
ES = [0x5674]
ES:[BX + 0xD576] = 0x3        ; target heat-surge counter = 3
AX = 0
[BP-0x34] = 0
0x50F5: [BP-0x7c] = AX        ; damage := 0
```

The counter `0xD576` is exactly the "heat surge" the end-of-round dissipation reads (§24.2): if
non-zero it adds **+6** to the heat-penalty accumulator (`0x6E`) and decrements. Inferno arms it at
**3**, so the target takes **+6 heat penalty per round for 3 rounds** (which then clamps at 30) and
**no direct damage**. Inferno is also grouped with the energy weapons `0x10–0x12` for the impact
VFX (`1000:5005` → `1000:63C6`, sprite `0x7C`).

**Bottom line:** close combat exists at **both scales** — infantry/personal **melee weapons**
(Cudgel/Knife/Sword/VibroBlade, "B&Blades") and the mech **Kick** (own skill class, TN 3, damage =
tonnage ÷ 5). The **rest of the tabletop physical suite (Punch, Club, Charge, DFA) is not
implemented**, and there is **no "tiles taking fire" / area-fire** mechanic; the only "fire" effect is
the **Inferno** weapon's heat surge.

---

## 28. COMBAT ANIMATIONS — coverage

| Animation | What it is | Status |
|-----------|------------|--------|
| **Weapon-impact VFX** (the "little animation at times") | `19EF:18EF` (`unknown_19EF_18EF_1B7DF`): a **13-iteration** sprite loop drawn at the **target tile** with VGA Set/Reset `0x3CE` — the hit sparkle/flash. Called **from the combat loop right after damage** (`1000:57FC`, `GC12:6886`) plus several other call sites. | ✅ documented (`engine/viewport.md` → "Impact VFX"; §7.10 pointer) |
| **Mech unit sprites (map)** | The mechs you see on the combat grid | ✅ **decoded 2026-09-29 (C11, below)**: `MECHSHAP.CMP` unit sprites, 2-frame walk cycles + wrecks; blitted by `1000:1983` at tile positions. |
| **Fire / impact FX** | Muzzle/fire and hit-effect art | ✅ `MECHSHAP` sprites: **Fire_Large `0x7C`**, Fire_Small `0x7D`, Impact_Small `0x7E`, Impact_Large `0x7F`. `1000:63C6` spawns Fire_Large at the target (energy/PPC/Inferno). |
| **Destruction / wreck** | On unit kill (status `0x406A → 0`) | ✅ the wreck is a **MECHSHAP sprite** (`Locust_Wreck 0x80`, `Commando_Wreck 0x81`); handler mapped §7.9 |
| **Left-panel animation (`O*.ANM`)** | The top-left panel is **mixed-use**: normally the command menu, but it also displays **`O*.ANM` animations**, a **generic 88×88 animation facility** reused across building/room interiors, story dramatisation, and combat dramatisation (firing, stomping, pilot reactions). | ✅ **trigger map closed** (C11b, 2026-11-05 — 16 static sites: boot O15, entries O0, EA-scripted clips incl. O9 stomp, combat O16/O5/O2 + variable sites). No persistent portrait (rebuild's `MechPortrait.cs` is invented). Clips `O0–O16`; per-site mode semantics + some clip identities still live-only. See §28.1a. |
| **Facing/turret animation** | — | n/a (no facing model — §7.15) |

**Note:** combat does **not** use the `fn135D` endgame-room graphics helpers (no combat call
sites); an earlier "building ANM system (`fn135D`)" label was wrong: ordinary BLD entry clips
use `DS:0x141A[bld_index]` → `0800:48B7(scene,1)` (2026-12-27e, see `engine/viewport.md`).
The ANM files O0–O16 are startup/combat/scene art; the combat hit "blink" is the `19EF:18EF`
direct-pixel sparkle plus the MECHSHAP fire sprite (below), not an ANM.

### 28.1 Combat sprite system — C11 (verified 2026-09-29)

> The art is fully documented outside this repo's `docs/`: the sprite IDs live in
> [`InceptionTools/Enums/SpriteEnum.cs`](../InceptionTools/Enums/SpriteEnum.cs) and the extraction
> grid in [`InceptionTools/AssetExtractor.cs`](../InceptionTools/AssetExtractor.cs) /
> [`InceptionTools/Graphics/Sprites.cs`](../InceptionTools/Graphics/Sprites.cs). This section ties them
> to the runtime code.

**Art: `MECHSHAP.CMP`** — the unit sprite sheet (the file list at `3EDB:0CC0`…`0x0CD0`). Sprites are
24×24 (`0x18×0x18`). Combat-relevant IDs:

| ID | Sprite | Notes |
|----|--------|-------|
| `0x78`/`0x79` | Locust combat **Right** 01/02 | 2-frame **walk cycle** |
| `0x7A`/`0x7B` | Locust combat **Left** 01/02 | 2-frame walk cycle |
| `0xA2`/`0xA3` | Commando combat **Forward**/**Rear** | |
| `0xA4`/`0xA5` | Commando combat **Right**/**Left** | |
| `0x7C`/`0x7D` | **Fire_Large** / **Fire_Small** | muzzle/fire FX |
| `0x7E`/`0x7F` | **Impact_Small** / **Impact_Large** | hit FX |
| `0x80`/`0x81` | **Locust_Wreck** / **Commando_Wreck** | destroyed mechs |

**Registration (setup):** `18AD:070A` = *Extract_Sprites_From_MECHSHAP(id, x, y, w, h)* decodes one
sprite from `MECHSHAP.CMP` into the runtime descriptor table `[0x56FC]:0x39FA + id*4` (4-byte far pointer: offset word + segment word to a heap-allocated decoded sprite; header byte+1=rows-1, byte+2=columns; readers use `[0x539E]`; live `[0x539E]=0x2A0F`).
Called in loops during game setup (`0697:040B`…, duplicated verbatim in segment `0D27:040B`), which
loads `MECHSHAP.CMP` into `3092:0x4614` first.

**Blit (combat):** `1000:1983(spriteId, x, y)` [true file offset `1000:0283`; `1000:1983`
is the Reko-linear label — old-gencode offsets carry a `+0x1700` shift, see note below] looks up
`[0x55C0]:0x39FA + id*4` and blits it (via `19EF:28EB`, or the text-mode path `187F:0x377`
when `w4FBA==2`). Combat-view redraw `1000:5847` (§25.5) calls it to draw the units at their
**map tile positions** (`1000:5EDB` x∈[0x68,0x140), `1000:6022`), the fire sprite, and the panel
text. Destination is the map buffer at **main-DS:0x244B** (the gencode's `0x1DDC` is the
*unrelocated* placeholder for the runtime data segment `0x1C6C` — verified via the segment
reloc on `mov dx,0x1C6C` in the real bytes).

**Sprite-id computation (verified in gencode + spot-checked vs real bytes):** both combat blits
compute `spriteId = fn0170_1732(0x18) + base` — base **`0x68`** for the acting-unit blit
(`1000:5EDB`) and **`0xFA`** for the target-unit blit (`1000:6022`).

**Stream-reader mechanism `fn0170_1732(id)` — fully decoded (gencode `GC1.cs:2511` +
real bytes at file `0x4B32`, cross-checked vs lossy Ghidra `FUN_1000_1732` at REA `0x11732`):**
a far-pointer table at `DS:[0x1F6 + id*4]` (offset word + segment word per stream). Loop head
(`0170:1798`): `SI=[ptr]; [ptr]++; ES=[seg]; AL=[ES:SI]` (auto-advancing read), sign-extend
to AX; if `AX ≥ 0` return AL (the sprite id); bytes `0x80–0xFC` are silently skipped.
Control ops: `0xFD` (−3) → read next byte into `ES:[id+0x396C]` with `ES=[0x53BE]` (side-channel
store — this is how the weapon→body-part map at `[slot]+0x396C` gets fed); `0xFE` (−2) → read
next byte N, rewind stream by N (`[ptr] −= N`); `0xFF` (−1) → back the pointer up one and re-read.
**`0xFF` resolved 2026-10-13: termination is by caller peek, not by the reader** — both in-repo
callers (`5847`'s name loop at `5A9B`, sprite loop at `6038`) PEEK `ES:[ptr]` for `0xFF` and stop
calling before `1732` can consume the terminator (re-arm per pass at `5707` keeps streams fresh),
so the `DEC`-and-reread branch is unreachable with well-formed streams — a latent fail-stop, not
live logic (confirming no interior `0xFF` needs one live trace). Actual `1732` call sites: `5A2C`/
`5A49` (5847 names), `5FFC` (sprite loop, id `0x18`), `5714` (panel update); `1000:5EDB`/`6022`
are the `1000:1983` sprite-*blit* sites consuming the ids (not `1732` callers). Streams are
**re-armed every presentation pass**: `1000:5707` copies the
unit's source far-pointer from `[0x563E]:0x25A+unit*4` into `[0x5640]:id*4+0x1F6`, then calls
`1732(id)` and stores the result to the display byte `[0x5642]:unit+0x409A` (`GC12.cs:6630`).

Static string data found in `DS` (file `+0x3A1B0`, byte-verified):
`DS:0x41D8` = `7C 7D 7C FF` (the fire-FX cycle: Fire_Large, Fire_Small, Fire_Large — consumed by
the target-unit loop whose pointer is initialised to `DS:0x41D8` at `1000:5FBB`), and the table
right after the `"Hit!\0"` string at `DS:0x3EE9` holds `FF`-terminated strings including
`00 78 79 FF` (file `0x3E0A3`: Locust Right walk pair) and `00 7A 7B FF` (file `0x3E0AB`:
Locust Left walk pair). Per-mech-type stream bytes beyond these (the `0x1F6` table is
runtime-populated) still need a live combat trace — **OPEN**.

**Walk-frame timing (verified vs real bytes at true `1000:47BE`):** the acting-unit blit block is
gated by `TEST [BP-0x4],3 / JNZ skip` — **M3.3b correction:** this 4th-pass gate is **Tandy only**
(`w4FBA==1`); EGA draws the unit blit and `1000:1919`/`1000:9193` refresh every pass. On
Tandy the unit blit/refresh run every 4th pass (`[BP-0x4]` is incremented per pass).
Successive passes consume successive string bytes, producing the 2-frame walk alternation.

**Cue stream — the SOUND sequencer (fully decoded, verified vs real bytes).**
`0000:30BF(cue)` [true offset `0000:19BF`] guards on `DS:[0x15C] ≠ 0`, then far-calls the cue
player [true offset `1000:7C52`; Reko-linear label `1000:9352`]. Both functions verified
instruction-for-instruction against r2 (`s 0x19BF`, `s 0x17C52` = linear−0x1700).

Phase 1 — cue→entry resolve: `idx = 0, n = cue−1`; loop while `stream[idx] ≠ 0`: if `n == 0`
stop; if `stream[idx+1] == 0 && stream[idx+2] == 0` → `n−−`; advance `idx` by the command
length (header `w ≤ 0x3E8` → +3; `w−0x3E8 == 1` → +6; `== 2/3/4` → +7; else +1). So cue id
`N` (1-based) selects the Nth `00 00`-terminated entry of the table at `DS:0x5008`
(file `0x3F1B8`, 18 entries).

Phase 2 — command player (cursor `idx`, opcode `op = w − 0x3E8`; Ghidra pseudocode
`FUN_27c5_0002`, REA linear `0x27C52`, 673-byte contiguous body — far cleaner than the
gencode version). Per-command register block, then one of five workers
(`27C5:02A3/02EB/0345/03A8/040B`; REA linears `0x27EF3/0x27F3B/0x27F95/0x27FF8/0x2805B`,
all five queried and mutually consistent). Every worker shares one skeleton —
`2FDC` + `046E` init, `for (i = 0; i < [count]; i++) { i = [delay]; inner(...); }`,
`04E4` teardown — so each command is **count × (inner + delay)**:

| Header | Len | Param roles (verified) | Worker (calls leaf inner) |
|--------|-----|------------------------|---------------------------|
| `w ≤ 0x3E8` | 3 | count=`w`→`[0x4612]`; freq→`[0x5700]:0x3984`; delay→`[0x5702]:0xE48C` | `02A3`: inner `047B(freq)` |
| `0x3E9` (op 1) | 6 | count=p1→`[0x4612]`; inner args p2/p3/p4→`[0x6c]/[0x3776]/[0x4312]`; delay=p5→`[0x398A]` | `02EB`: inner `059A(p2,p3,p4)` |
| `0x3EA` (op 2) | 7 | count=p1; inner args p2/p3/p4/p5→`[0]/[0x39F4]/[0x4000]/[0x4034]`; delay=p6→`[0x62]` | `0345`: inner `0643(p2..p5)` |
| `0x3EB` (op 3) | 7 | count=p1; inner args p2/p3/p4/p5→`[0x398C]/[0x39A2]/[0x39F6]/[0x3FF2]`; delay=p6→`[0x9C]` | `03A8`: inner `0747(p2..p5)` |
| `0x3EC` (op 4) | 7 | same layout as op 3 | `040B`: inner `07DA(p2..p5)` |
| `op ≥ 5` | 1 | — (consumed, no-op) | — |

So `0x3EB` vs `0x3EC` differ **only in the leaf inner** (`0747` vs `07DA`) — same 6-param
layout. Leaf-level PIT programming (below) is unchanged. **Correction (2026-12-23):** `DS:0x5006 = 5`
is the static EXE word at file `0x3F1B6` (`05 00`), not a runtime-calibrated bound —
`0DAB:0C8F` overwrites it at runtime with `max((w3FF4-4)/6, 1)`; C uses the static 5
(parser HARNESS; runtime calibration OPEN). Note the player keeps a dead
read of `[0x56FE]` before the `−1000` (status poll or decompiler artifact).

Every command ends with speaker-off (`0x18134` → `187F:0x51`: `and 0x61,0xFC`).
`187F` sound API (all byte-verified): `0x1C` = PIT init (`out 0x43,0xB6`, ch.2 square wave);
`0x30` = tone on (`out 0x42` divisor lo/hi, `or 0x61,3`); `0x51`/`0x67` = speaker off;
`0x7D` = speaker-bit toggle + rotate counter; `0xA9` = calibrated `loop` delay. **No video
ports and no `INT 10h` anywhere in this path — the cue stream is sound-only.** Freq words are
PIT divisors (`f = 1193182/N`, e.g. cue 6's `07D0/0BB8/0FA0/1388/1B58/2710` = 596→119 Hz
descending arpeggio); the `w0 ≤ 0x3E8` word lands in `[0x4612]` but its post-play comparison
result is discarded (vestigial).

Cue→entry map (entry = word-index from `DS:0x5008`):

| Cue | Entry (DS off) | Commands |
|-----|----------------|----------|
| 1 | w0 (`0x5008`) | `03EA(0001 03E8 01F4 0064 0001 000A)` + trailer |
| 2 | w10 (`0x501C`) | `03EA(0001 1770 1B58 000A 0001 000A)` + trailer |
| 3 | w20 (`0x5030`) | `03EA(0005 000A 0320 0014 0003 0032)` + trailer |
| 4 | w30 (`0x5044`) | `03EC(0001 0032 03E8 0005 0005 00AF)` + trailer |
| 5 | w40 (`0x5058`) | `03EC(0001 000A 0032 0005 0005 0001)` + trailer |
| 6 | w50 (`0x506C`) | six 3-word tones (`07D0/0BB8/0FA0/1388/1B58/2710` × dur 2) + trailer |
| 7 | w71 (`0x5096`) | 2× `03EC` + trailer |
| 8 | w88 (`0x50B8`) | 3× `03EC` + trailer |
| 9 | w112 (`0x50E8`) | `03EB(0004 01F4 0190 012C 0001 0001)` + trailer |
| 10 | w122 (`0x50FC`) | `03EA(0014 0064 0032 0001 0064 0028)` + trailer |
| 11 | w132 (`0x5110`) | 3× `03EA` + trailer |
| 12 | w156 (`0x5140`) | `03EC` + `03EB` + trailer |
| 13 | w173 (`0x5162`) | 4× `03E9` (rising param `00C8/012C/0190/01F4`) + trailer |
| 14 | w200 (`0x5198`) | 7× `03EB`/`03EC` + trailer |
| 15 | w252 (`0x5200`) | six 3-word tones (`033E/02A8/0258` ×2, w0=`14`) + trailer |
| 16 | w273 (`0x522A`) | six 3-word tones (w0=`1E`) + trailer |
| 17 | w294 (`0x5254`) | `03EB(0028 0096 0014 000A 0002 000A)` + trailer |
| 18 | w304 (`0x5268`) | `03E9(0005 0FA0 07D0 0001 0001)` + trailer |

(Each entry ends with the trailer `0001 0000 0000`; the `00 00` pair is the entry terminator
the walker counts. Cue 19+ does not exist — the walker runs into the zero fill and exits
without playing.)

Cue-id call sites (all in/near `1000:5847` unless noted; gencode-verified, representative sites
spot-checked vs real bytes, e.g. `lcall 0:0x19BF` at true `1000:43AB`):

| Cue | Context |
|-----|---------|
| `0xD` | weapon slot < 3 (personal weapons) |
| `0x3` | weapon ∈ {0x9, 0x13–0x17} |
| `0x5` | weapon == 3 |
| `0x6` | weapon ∈ {7, 8} (= the descending arpeggio, cue 6 ✓) |
| `0xB` | weapon ∈ {4, 5, 6} |
| `0x1` | unit class == 1 (panel branch) |
| `0x2`/`0x9` | unit class ≠ 1, selected by `[BP-0x8]` |
| `0x4` | hit (`[BP+0x16] ≠ 0`, weapon ≥ 7) |
| `0x8` | kill — played right after the `1000:4279` wreck-sprite draw |
| `0x7` | training-dummy chain (`1000:7BF6` → `30BF(0x7)` → `1000:7C1A`…) |
| `0x12` (18) | outside combat: module `0FA1` (`play` after two `1000:17BB` calls) |

> Address-note (applies to this whole section): old-Spice86 gencode labels (`1000:9352`,
> `0000:30BF`, `1000:1983`, `1000:5847`…) are **Reko-linear** (`phys + 0x1700`) and its segment
> constants are **unrelocated** (`0x1DDC` = runtime DS `0x1C6C`). True r2 physical addresses are
> given in brackets where verified. The control-flow logic itself matches the real bytes exactly.

**C implementation (M6.2a `da51c2b`, 2026-12-23, group 47):** new `btech-c/src/audio.c/.h`
loads `DS:0x5008` from EXE file `0x3F1B8` (18 entries; start word indices 0,10,20,30,40,50,
71,88,112,122,132,156,173,200,252,273,294,304; zero fill at word 313), implements the
1-based entry resolver and command walker (`<=0x3E8` tone/op2 sweeps; ops1/3/4 reduced to
CLICK events keeping their projected count/delay), projects `AudioTone{divisor,hz,ms,op,flags}`
with `hz=1193182/divisor`. Exact: cue selection/entry map, command order/lengths/operands,
simple-tone and op-2 sweep divisors (`2386..800 Hz` for cue1; cue6 8 events 596→119 Hz),
invalid-cue no-ops. HARNESS/APPROX (`AUDIO_EV_APPROX`): duration = busy-loop iterations ×
1 µs nominal clamped 2–2000 ms, cue normalized to 2 s, ops1/3/4 pitch/envelope/vibrato
shapes and `DS:0x15C` enable guard, exact 8088/PIT/Tandy timing. `loop.c` `BLD_EV_SOUND`
(`E4`) calls `audio_play_cue(arg0)`; `main.c` loads cue table at hand-off (`--new-game`/title)
and forwards projected tones to the existing SDL2 square-wave backend; `audio_play_cue` API
exposed for future combat/menu `0800:19BF` call sites. 47 OK groups; smoke SDL dummy clean.
`main-loop.md`/WIP/PLAN/README/wiki synced.

**C11b — the left-panel event animations are `O*.ANM` clips (not MECHSHAP, not the `19EF:18EF`
sparkle).** The top-left panel is a **generic 88×88 ANM surface**: it shows pilot/cockpit portraits,
building interiors, and **combat clips** (a mech firing, a mech stomping infantry, a pilot taking a
hit). The 1988 print ad illustrates this with a **collage of real game pieces** arranged by an artist —
genuine game art, but *not a literal single screenshot* — so treat the real `O*.ANM` files as ground
truth for pixel details and the ad only as a pointer to which clips exist.

Clip contents below are from a **verified ANM decoder** (2026-09-29): the decoder was reconstructed from
the real routine at `1000:AC12` (`mov dx,0xF20`; big-endian extended run; `xor es:[di],al` delta —
`r2`/Reko agree) and reproduces the file structure exactly (`O0 = 18` complete/playable
frames, corrected 2026-12-22 from old 19=run+1). See
[`formats/anm-format.md`](formats/anm-format.md).

| Clip | Content (rendered from the actual file) |
|------|------------------------------------------|
| `O0` | empty cockpit / forward dashboard view |
| `O2`, `O5`, `O12`, `O13` | character portraits (pilot/operator/female); `O5`'s later frames add a small **walking figure** (the escape) |
| `O7` | infantry soldier with rifle |
| `O9` | **mech stomping a downed pilot/wreck** — a large leg/foot descends over a small figure *(this is the "stomp")* |
| `O16` | mech **firing twin beams** into an explosion (file is outside the game's `0…0x0F` table) |

**ANMs are a generic animation resource, not a "combat" or "story" subsystem.** The `O0.ANM`–`O21.ANM`
files are 88×88 animations that the top-left (or full) panel displays on demand; the *game logic*
decides when. They are reused across contexts — building/room interiors, story beats, and combat
dramatisation — so there is **no separate "combat ANM" vs "story ANM" split**. Treat any individual
clip as a reusable asset.

- **Example of a combat-context clip:** the **stomp = `O9`** (a Kurita Jenner crushing a downed pilot)
  is seen around the post-training **Kurita raid** — the `TRAINING.BLD` narrative (~offset 5900–6200)
  reads *"One of the Kuritan Jenner tries to crush you in your Mech's cockpit — but you barely
  escape…"*, then *"You manage to hide in the trees"*
  ([`story/story-system.md`](story/story-system.md) §17.9). It is played through the location/BLD ANM
  path (`fn135D`), which is why combat code has **no direct xref** — even though the player
  experiences it *as part of* combat.

#### 28.1a The ANM player and the trigger→clip map (C11b)

**Player = `0000:48B7`** (Reko `0170:48B7`, aliased `0000:5FB7`; r2 phys `0x48B7`). Signature
`play_anm(index, mode)`: it writes `'O'` into a filename buffer (`ES=[0x53FE]` = seg `0xA800`, at
`+0x12`), builds `"O<index>.ANM"`, loads it, then loops the frame decoder (`1000:AC12`, §28.1) + the
panel blit until a stop flag (`ES:[0x53C4]:0xE48A` / `ES:[0x53C6]:0x42C3`) is set. `mode != 8` adds a
delay via `18AD:0006(0x32)`. Verified against r2.

**Index special-cases in the player** (`[BP+6]`=index, `[BP+8]`=mode): index `0`/`2`/`6` or `>7` sets an
internal "simple" flag; `8` → `[BP-2]=6`; `9<index<0x10` and `index>0x10` take extra branches
(`0000:3FCC(1/2)` viewport setup, `[0x2A02:0x12]` + `19EF:33D0`). So the player itself understands
indices beyond 15 (e.g. `0x10`).

**All 9 call sites** (r2 `lcall 0:0x48B7`, enumerated). Addresses are **r2 physical**; the Reko label is
`physical + 0x1700` (`r2 0x13BB9` = Reko linear `0x152B9` = `1000:52B9`). (The `.cs` codegen uses Reko
linear addresses, which are `+0x1700` from the file's physical layout — do not conflate them.)

| # | Site (r2 phys) | Reko | Context (from surrounding code) | `index` → clip |
|---|----------------|------|----------------------------------|----------------|
| 1 | `0x13BB9` | `1000:52B9` | **combat** post-fire (guard `[0x5646]:0x2E3A≠0`) | **`0x10` → `O16`** (mech firing) |
| 2 | `0x13BEE` | `1000:52EE` | **combat** post-fire (`[0x564C]:0x4586≠0`, class match) | **`0x5` → `O5`** (pilot) |
| 3 | `0x1133E` | `1000:2A3E` | combat/training per-scene (`[bp-8]==1`) | `2` → `O2` (portrait) |
| 4 | `0x14956` | `1000:6056` | combat **attack presentation** (after `lcall 0x173d:6`) | `[bp-0x24]` ∈ **{1,3,4,7}** → **`O1`/`O3`/`O4`/`O7`** (see below) |
| 5 | `0x14DE0` | `1000:64E0` | per-unit loop (guard `[0x56A0]:0x3938==0`) | `0` → `O0` (cockpit) |
| 6 | `0x15DC6` | `1000:74C6` | after **room push/pop** `0FDC:1C9B`/`1A26` | `0` → `O0` |
| 7 | `0x8985` | `0800:2085` | script step (counter reaches 2) | `0` → `O0` |
| 8 | `0x7E6C` | `0800:156C` | script step (guard `[unit+0x141A]≠0`) | `byte[unit+0x141A]` (**variable**) |
| 9 | `0x827E` | `0800:197E` | script-step (guard `[0x5462]:0x3938==0`) | `next-script-byte` (**variable**) |

Fixed indices seen: **`O0` (cockpit), `O2` (portrait), `O5` (pilot), `O16` (mech firing), `O1`/`O3`/`O4`/`O7`** (attack clips, below).

**Combat attack-clip selector (site 4).** In the presenter `ghidra_guess_1000_5847` (= `1465:12C7`),
`[BP-0x24]` is the clip index and is set by the attack kind (`Reko` @ `1AE8:143B/1608-1654`):
`[BP-0x24]=1` when weapon index ∈ {0x0A,0x0B} and `[BP+8]` (target slot) ∈ [0,4) ∪ [0xC,0x10);
`=3` when weapon 0x0F..0x12, firer `[BP+6]≥0xC` (enemy), target slot 0 and `D55E[firer]≠0`;
`=4` when weapon 0x0F..0x12 and party firer (`<0xC`) with `D55E[firer]==0`; `=7` when party
firer with `D55E[firer]!=0`. So a combat attack plays **`O1`/`O3`/`O4`/`O7`** (site 4) plus the
post-fire `O16`/`O5`; the `play_anm` entry consumes 1 raw `0BC0` byte regardless of the clip id.

**Sites 7–9 are driven by a byte-script interpreter** — `fcn.00007f80(script_far_ptr)` (found via `pdc`):
it reads opcode bytes through `ES:SI` (`ES`=`[bp+8]`, `SI`=`[bp+6]`), and for opcodes `0xE4`–`0xFF`
does `ax = op-0xFFE4; jmp word cs:[bx+0x5B1]` — a **0x1C-entry near-jump table at `cs:[0x5B1]`**. One of
those handlers is site 9: *play ANM `(next script byte, mode byte)`*. This is the **opening/cutscene
sequencer**, and it is where the non-combat clips (`O7`/`O9`/`O12`/`O13`/…) are chosen.

**Site 8** is a different handler: `fcn.00007dc8(sceneId)` plays
`play_anm(byte[sceneId + 0x141A], 1)` — a **scene→ANM byte table at `DS:0x141A`** (file `0x3B5CA`,
byte-verified 2026-10-13): 26 entries `00 11 00 15 15 12 00 00 12 00 14 13 00 00 00 15 00×10`
(scenes 0–25; nonzero = 17–21: scene 1→O17, 3→O21, 4→O21, 5→O18, 8→O18, 10→O20, 11→O19, 15→O21).
Actual guard sequence in the body: `cmp byte[sceneId+0x141A],0` → none; `cmp ax,0x12 / je skip;
cmp ax,0x16 / jge skip` — i.e. scene ids `0x13–0x15` are first **remapped through the
`[0x5460]:0x4602` building/slot table** (same table the map→BLD chain uses; runtime-loaded,
not statically dumpable). `0` = no ANM; after the lookup it calls the byte-script at `0x7F80`.

So **combat does play ANMs** (`O16` firing + `O5` pilot in the post-fire path; `O2` in the training
path), rooms use `O0`, and the cutscene sequencer + scene table drive the rest.

**Reconciliation (2026-11-05): r2's 9 sites → Reko's 11 static call sites.**
r2 searched only `lcall 0:0x48B7` (far, segment 0); Reko also finds the near
call in `fn0800_0000` and `0800`-segment far calls (same physical target —
segment aliasing). Ghidra (`FUN_1000_48b7`) confirms 6/10 direct callers
(`0x10000`, `0x17dc8` = loader, `0x183e9` = 0629, +3 combat/dispatcher bodies);
the rest are interpreter-indirect (EA) or near-calls Ghidra doesn't list.
Full static table (last-push = index; `play_anm(index, mode)`):

| # | Site (Reko) | Context | Guard | Index → clip |
|---|-------------|---------|-------|--------------|
| 1 | `fn1AE8:post-fire` (r2 `0x13BB9`) | combat post-fire | `[2E3A]≠0` | `0x10` → `O16` (firing) |
| 2 | `fn1AE8:post-fire` (r2 `0x13BEE`) | combat post-fire, class match | `[4586]≠0` | `0x5` → `O5` (pilot) |
| 3 | `1000:2A3E` (r2 `0x1133E`) | combat/training per-scene | `[bp-8]==1` | `2` → `O2` |
| 4 | `1000:6056` (r2 `0x14956`) | attack presentation | — (selector §above) | `[bp-0x24]` ∈ {1,3,4,7} |
| 5 | per-unit loop (r2 `0x14DE0`) | `3938==0` | — | `0` → `O0` |
| 6 | rooms (r2 `0x15DC6`) | after `0FDC:1C9B/1A26` | — | `0` → `O0` |
| 7 | `fn0800_0000` (near call — r2-missed) | **game start** (new + loaded) | none | **`0x0F` → `O15`, mode 0** |
| 8 | `fn0FDC_0008` loader | building entry, post-decrypt | table byte ≠0 | `byte[bld+0x141A]`, mode 1 |
| 9 | `fn0FDC_01C0` handler `EA/0494` | BLD script | `w3938==0` | `cond` → `O<cond>`, mode `action` |
| 10 | `fn0FDC_0629` loop (`0B0D`) | mission debrief, 3rd pass | counter==2 | `0` → `O0`, mode 0 |
| 11 | `fn183B_000A` (`0F80`) | post-combat unit report | unit==1 | `2` → `O2`, mode 1 |
| 12 | `fn1AE8_000C` (r2-missed) | combat, room-active | `[bp-28]==0x0D`, `E48E≠0` | `0x10` → `O16`, variable mode |
| 13 | `fn1AE8_000C` (r2-missed) | combat | `[2E3A]≠0` | `5` → `O5`, variable mode |
| 14 | `fn1AE8_12C7` (`1AD0`) | combat positional | indirect `≠0xFF`, `[bp-24]≠0` | `[bp-24]` (variable), mode 0 |
| 15 | `fn1CD3_0004` case `0x01` (`00AC`) | **every building entry** | `w3938==0` | `0` → `O0`, mode 0 |
| 16 | `fn1CD3_0004` case `0x23` (`1082`) | arena setup | — | `0` → `O0`, mode 0 |

**Guards closed:** `0x2E3A` = post-combat outcome word (set by `fn183B:2556`
next to the `0x2E38` message flag; exact enum OPEN — read `2556`);
`0x4586` = story-pending flag (set by `fn1631_11AB` story-property update,
cleared in `fn1AE8_000C`/`fn1543_0A35`; exact lifecycle OPEN).
**Site 9 = BLD `EA` opcode** (`0494`: `EA cond action` plays `O<cond>` mode
`<action>` iff `w3938==0`); the `cs:[0x5B1]` table is the `fn0FDC_01C0`
dispatch itself (file `0xB771`, 28 entries — enumerated in S3). Scripted-ANM
map (game-domain `EA` scan): THEATER ×9 ambience (`O0/O1/O2/O3/O4/O7/O8/O9`
modes 1–2), TRAINING invasion `EA 9,1` (**`O9` stomp** — the Jenner-crush
clip), WINSCENE `O11–O14`, HOSPITAL/JAIL/PARTY/REPAIR `O6`/`O10`,
BARRACKS `O8`, CITADEL `O0`.

**Still open (C11b residuals, all live):** `O15` content (plays at every boot —
trivially observable); per-site mode semantics; `O6/O8/O10/O12–O14` clip
identities; `1AE8_12C7 [bp-24]` source; `2556` outcome enum; `0x4586` exact
lifecycle; `[0x5460]:0x4602` remap contents (site-8 path).

**M4.2b sound hooks landed (`54bbcbc`, 2026-12-24, group 54):** `audio.c/.h` adds `audio_set_cue_cb`, `audio_set_enabled`/`audio_enabled` (`[015C]` image initial word 1 at DS:0x15C/file 0x3A30C; toggled by options menu `xor byte [015C],1` at `0800:3CE4`), `audio_last_cue`; `battle.c/.h` adds `BattleSoundCb`/`battle_set_sound_cb`. E4 `0FDC:0599`→`0800:19BF` guard `[015C]` then `1000:7C52` (`1FC5:0002`) with 0 RNG; event bridge plays when a sink is installed and legacy/one-shot/scripted paths call `audio_play_cue` directly (never dropped); hit cue 4 (`1AE8:1A14`) wired through `battle_set_sound_cb`. Audited 19BF sites: `0800:4A7A`=0C, E4=operand, `11B8:1739`=0E, `135D`=0F/10/11/0A, `1631:1A13`=12, `1AE8`=0D/03/05/06/0B/01/09-or-02/04/08/07. Other 19BF presentation sites not run by the C model (range cues, `19FE`, `1C7A`, `1CA3`, `48B7(0,0)`, `11B8/135D/1631` UI) remain OPEN/HARNESS; exact leaf/PIT timing and runtime `0x5006` calibration remain HARNESS/OPEN. Also corrected: `1F3D:0287` remaps `'h'(0x68)→'H'(0x48)`, not F10 (`207F:0B8A` negates extended keys; F10=`0xFFBC`).

### M3.1 natural encounters + spawner integration — landed 2026-12-24 (`b74b749` / `5ff15cd`, 59 OK)

- **Trigger/gate (`0800:0287..02B5`):** `207F:0BC0` draw is unconditional, then
  `(RNG & (s16)D330)==0 && D310!=0 && D346==0`. `D335` is decremented at `0800:0224` but never
  tested; `D33D`/`w014A`/`b0057`/`D30C[0]` are not gates. **`D310` correction:** it is
  `D30C[4]`, the invasion flag — only EXE writer is mission grading `0FDC:0629` (`r2 0x8ABE`),
  set when `[3772]` is armed (`D311=1` if `C724!=0xFF`); pristine game has **no random
  encounters until invasion**. Old "world-map active flag / writer 0FDC:1075" label wrong.
- **Code/APIs:** `loop.c/.h` `loop_encounter_gate`/`loop_encounter_roll`, `LoopCombatSource`
  STAGED/NATURAL, `loop_set_combat_source`, `LoopNaturalResult` + `loop_natural_result`/
  `loop_arena_result`, `loop_stage_natural_bld`/`loop_natural_bld`, `loop_combat_arena`, internal
  stage/AI/outcome/141a/bld-return/sync helpers; `phase_timer` skips the `0800` body while
  BLD/quiz/prompt/mission owns flow; `new_game_session_in/out` sync D310/D330/D335/D346;
  `loop_run` selects NATURAL; `battle.c/.h` `battle_setup_scan_28db`, `battle_marker_27c9`; CLI
  `--encounter MASK` stages D310=1/D330=MASK for acceptance.
- **`183B:28DB` exact:** center slot `C620==8 ? 4 : (s8)C620` via `17BB` seek + `1314` + `1DF8`;
  `[5614/5616]` step cursor; first active slot 12..23; budget `0x1E`; origin `(26,12)`;
  `1631:0006` with `[458E/4590]` advances; restore `2AA3` (`17BB`+`1314`). Quirk: immediate
  match at loop top returns 0, only in-loop reach sets 1. **`183B:000A` arg0:** saves 4024/4056
  → D390/D392 (stride 0x1A), clears arrays, places story 0..3 (3A26/2A) and records 0..7 with
  `C620>=8` (3A16/1E), calls the spawner only for arg0, sets `37FE=0x0F`, scans active 12..23,
  replaces flag with 28DB result, then 141A.
- **RNG sequences:** exactly 1 raw draw per `0800` iteration (0 while suspended in frame-
  interleaved loop). Natural pin seed `04 03 02`: spawner **92 draws / 6 rejection re-rolls**,
  end `DB D6 35`, records 10/13/15, story 7 WASP selector 1, active `{15,18,21,23}` (matches
  C1a reference). GAME5+captured live battle map seed `04 03 02`: 91 draws/6 rej/`B6 EB 1A`/
  rec `A4`/story 0/active `A40000`/28DB 0 abort; seed `10 03 02`: 43 draws/3 rej/`C0 40 50`/
  rec `04`/story `01`/active `00041000`/28DB 1 → 3 rounds/3 shots/final `B9 D9 6B`, credits
  57→60, D335=0. Arena HARNESS: 0 spawner draws/21 rounds/271 shots/RNG `B3 07 B1`. Traitor
  `D330 0xFB→0x7F`, `C614[2] byte0=FF`. Real play first battle: 9 rounds/49 shots, RNG
  `27AD85` (fresh party wipe), cursor `0C45/C019` preserved.
- **Tests/real play:** new group 59 `selftest_encounter_spawn` (gate truth table masks
  `00/1F/7F/80/FB`, D310/D346/NULL, cadence, 28DB reach/budget/no-target/NULL/immediate quirk,
  natural spawner pin + `D55E[15]=0x92`, 409A mirror, 141A restore, twin determinism,
  blocked-map no-engagement, traitor cleanup, arena runner, GAME5/captured-map abort+battle
  pins, BLD suspension); **59 OK** data/no-data; 58 prior groups/26 BLD pins/fresh pins
  unchanged. Real SDL Xvfb :97 default title→prompt Yes→O15→MAP1 (startup 425 frames, phase
  DONE); `--encounter 0x1F` fired natural encounter → 9 rounds/49 shots → returned to world
  cursor `0C45/C019` without wipe-flag corruption; `--new-game --encounter 0x1F --frames N`;
  screenshots via `--dump-fb FILE.ppm` (320×200 P6, 192015 B; no interactive screenshot tool).
  M4.1 training/M4.3 building-entry regressions remain covered by headless groups 52/56/57/58.
- **HARNESS/OPEN:** 183B presentation (menus/messages/animation/27C9 call sites) replaced by
  AI executor; 28DB scroll/anim presentation not modeled; arena `183B(arg1/2)` staging HARNESS
  (`loop_combat_arena` + `pos_4014/4046` mirrors; deliberately not auto-wired into mission
  scene setup; U-C12 arena setup/render OPEN). **Closed/revised M3.2a `cd21f72`:** live-world
  prop `0x0F` is the `--world` HARNESS origin cursor `(0,2)` reading `0xB0B-0x11` dither tail;
  real cursor `0C45/C019` gives passable window 576/576 and natural encounters place/run; unified
  24-slot record views (`400C=4004+8` etc) + `409A` 24 slots; `40A2` writers only (no reader in
  exported Reko); party-wipe death prompt/restart later closed M3.3a `4964d7b`.

### M3.2a combat integration closure — landed 2026-12-24 (`cd21f72`, 60 OK)

- **Live-world prop-`0x0F` root cause:** not a staging bug — `--world` HARNESS origin cursor `(0,2)`
  makes `((x|y)>>8)==0`, so `207F:104E` reads `0xB0B-0x11` dither tail (`0x0F`). Real new-game
  cursor `0C45/C019` gives 576/576 passable centers and natural encounters place/run; dither
  ruled out. `207F:1314` over all 4096 MAP1 cursors gives identical `0x7AD` windows for 64K vs
  `0x3000` battle copy (`BATTLE_MAP_RAW_MAX` sufficient for MAP1).
- **Unified 24-slot record views:** `1CD3:283` `[5484]:400C = 4004+8`; `183B` uses one segment
  for `4004/400C`, `4036/403E`, `406A/4072`; `0800:0C06`/`11B8:11C6` agree. `bld.h`
  `BLD_REC_X/Y/ACTIVE` (`+8`), `pos_409a` 12→24, removed separate `pos_4072`/`arena_y_403e`;
  `bld.c` snapshot/`104E`/arena escape updated; `loop.c` applies `183B:01F8/025E` position+active
  writes and mirrors 24-slot `409A/D55E/40A2` both ways; `world_overlay/world_anim/saveload/
  mission` use unified views/24-slot `409A`.
- **183B args:** arg 0 saves `4024/4056→D390/D392`; arg≠0 skips save and spawner/`28DB`, forcing
  engagement (`047C`); arg 2 runs `1314/1DF8` map state (presentation `18EF/0E4B/06C3` HARNESS);
  `[5474]:3772` drives pre-loop prompt latch. `LoopNaturalResult` adds `saved_positions`,
  `forced_engaged`, `render_map`, `invasion_prompt`.
- **`40A2`:** writers `0DAB:1925/2230`, `0FDC:2086`, `11B8:1818`; **M3.2b `3a23991`
  exhaustive whole-EXE `A2 40` scan finds exactly those 4 writer stores and no consumer → write-only**.
- **Tests/real play:** group 60 `selftest_combat_integration` — 24-slot stage/mirror/twins,
  arena args 1/2 (`forced_engaged`, `render_map`, `invasion_prompt`, 0 spawner draws), NULL rng,
  data-backed live MAP1 natural encounter active `00A40000`/91 spawner draws/6 rejects/**0
  rounds/0 shots on the corrected city map** (old 12/39 was inverted-map; scan not engaged)/
  cursor `0C45/C019` preserved/world `1DE9` retained; **60 OK** data/no-data;
  59 prior groups/26 BLD pins/fresh pins unchanged. Real Xvfb :97 SDL title→prompt Yes→O15→MAP1
  (638 frames, DONE); `--encounter 0x1F` live MAP1 first natural encounter active `00EF0000`,
  193 draws/16 rejects, 9 rounds/49 shots, party wipe, RNG `27AD85`, cursor preserved; further
  encounters staged/returned without abort.
- **OPEN (M3.2b; closed/revised by M3.2b `3a23991` below):** `183B` presentation menus/
  messages/animation; `0629(8)` arena auto-wire (`scene_setup(2)`/`loop_combat_arena`);
  `3992` host `14C3`; `40A2` consumer; `4014/4024` same-segment overlap; `D55E` live-capture
  staging; remaining U-C11 items; party wipe death prompt/restart (closed M3.3a `4964d7b`). **Closed M3.2b:** arena
  `0629(8)` auto-wire/scene_setup(2) + synchronous chain, D32D verdict, 3992 shared word/writers/
  readers, 4014/4024 overlap view sync, 40A2 write-only/no consumer, [569A]:0x65B URBANMECH,
  marker 0x7C unpack/toggle two-frame animation.

### M3.2b combat engine residual closure — landed 2026-12-25 (`0a531c5` / `3a23991`, 61 OK)

- **Arena auto-wire U-C12:** `1CD3:1082` (file `0x191B2`) `push 8; lcall 0FDC:0629`; `0FDC:07F7`
  = `0D49(0x81,0)` → `183B:000A(2)` → `jmp 0745`; `0FDC:0894` forces `[bp-10]=1` for arg 8 so
  the world inner loop never runs and epilogue `0D1D` is in the same far call → **synchronous**.
  `bld.c` arena case 0x23 routes `0629(8)` through `BldLink.mission` when present (legacy
  `BLD_UI_0FDC_0629` otherwise); `loop.h/.c` `loop_mission_start(st, arg)` thin wrapper, arg 8
  driven synchronously, `scene_setup(2)` runs `loop_combat_arena(2, rng)`;
  `combat_arena_verdict` (D32D) + `setup_arg`/3992 staging in `combat_stage_from_bld`.
- **D32D verdict (`183B:136D`):** `[014A]==0` → no write; `3772!=0` → elude path; `[bp-0C]!=0` →
  no write where `[bp-0C]` is set at `183B:0D09` iff `D32F!=0 && 406A[0]!=0 && 0x900<4004[0]<0xA07`;
  else `D32D=1`, cleared to 0 if `C724[0]==FF`. ARENA.BLD `F7 21` pays +500 or takes loss branch.
- **`3992` shared word:** `BldState.ui_3992` ([547C]/[55F8]/[559E], added to `BldSnap`); writers
  `183B:056B` (clear at entry), `183B:06D1` (flee && arg>0), `1631:06EC` (attacker slot <0xC);
  readers `183B:07D0..0812`, `0FDC:0C88` (mission args 2–7 pass gate); loop mirrors 3992 +
  credits shared-word sync; `battle` ORDER_FLEE writes `3992`.
- **`4014/4024` same-segment overlap resolved:** `4024 = 4014+0x10`, `4056 = 4046+0x10`; macros
  `BLD_POS_4024_X/Y`, `BLD_POS_4056_Y`, `bld_pos_4024_sync(st, to_4014)`; sites `0FDC:0D70`,
  `183B:0067/141A`, `0800:2517/31C8/6006…`, `11B8:1725`, `1CD3:2242/2267`, synced at arena
  boundary (`0D49` read, `141A` restore).
- **`[569A]:0x65B` resolved:** DS:0x569A file `0x3F84A` = `0x27E8`, identical to DS:0x54F2
  (file `0x3F6A2`) and far pointers DS:0x2DF8; runtime `0x2965`; `0x65B = 0x2F0 + 7*0x7D` =
  **URBANMECH** template (EXE file `0x2B8DB`, FNV-1a32 `0824F0ED`); `battle.c` default
  `room_story_src` = URBANMECH.
- **Marker 0x7C / D497/D517 resolved:** `183B:27C9` packs `D497=(x|y)>>8`, `D4D7=x&0x7F`,
  `D517=y&0x7F`; `0800:2A93` unpacks `x=D4D7|((D497&0x0F)<<8)`, `y=D517|((D497&0xF0)<<8)`;
  `0800:2AF7/2B0C` toggles bit0 when `(id&0x7E)==0x7C` → two-frame impact animation.
  `story.h/.c` `story_marker_unpack`, `story_marker_anim_toggle`.
- **`40A2` closed as write-only:** exhaustive whole-EXE scan for byte pair `A2 40` (direct
  operands, register loads, stored pointers) finds exactly 4 hits, all writer stores
  (`0DAB:1925/2230`, `0FDC:2086`, `11B8:1818`) → **no consumer exists in shipped image**.
- **Tests/real play:** new group 61 `selftest_combat_residual` — 4024↔4014 view sync both
  directions/NULL, marker pack/unpack/toggle/ring wrap, URBANMECH identity+FNV, flee 3992
  (arg2 vs arg0), full arena BLD run (`F5 23` → mission `0629(8)` → combat → D32D → `F7 21`/
  `E5` reward) win/loss verdicts, credits consistency, D390 save/restore through alias, twin
  determinism; **61 OK** data/no-data; 60 prior groups/26 BLD pins/fresh pins unchanged.
  Real SDL: `--new-game` MAP1 rendered (`--dump-fb` 320×200 P6 192015 B); title runs to
  `MUSIC_WAIT` without keys (key injection limitation); natural encounter verified under gdb
  on `-O0` build: 183B arg0, spawn=1, 9 rounds/49 shots, 193 spawner draws, active `00EF0000`,
  cursor `0C45/C019` preserved; ALSA "Unknown PCM default" non-fatal (exit 0). Real arena play
  needs menu keys; group 61 covers deterministically.
- **Still OPEN:** `D55E` clip identity at `1AE8:1623/1639` (live capture; all exported sites
  already modelled), C620 band/writer unification, dummy-flag live writer, `16AB` presentation/
  manual redraw, tail scratch-gate attribution, unbounded no-target/193B originals (C guards
  kept), AI `f88978` probe, movement/`0006` parity/full 12-pass turn order beyond sequenced
  engine, `183B` presentation menus/messages, party-wipe death prompt/restart in `loop_run`
  (closed M3.3a `4964d7b`), `32AE/3750/D346` live checks.

### M3.3a combat loop wiring + battle presentation bridge — landed 2026-12-25 (`4964d7b`, 62 OK)

- **Loop wiring (natural/arena):** `loop.h/.c` adds `LoopBattleMessage` (`SETUP/ROUND/HIT/MISS/
  KILL/VICTORY/ELUDE/WIPE`), `LoopBattlePresentFn` + `loop_set_battle_present_cb`,
  `loop_battle_view_draw(const BattleState*, message, text)` + `LoopBattleViewAudit` (`frames`,
  `units_drawn`, `last_fnv`, data-independent `panel_fnv`, `last_message`, `panel_unit`,
  armor/structure/heat bar values) + `loop_battle_view_reset`, `loop_set_battle_shot_path`
  (HARNESS PPM capture), `loop_stage_combat_salvage_cb`/`loop_stage_combat_swap_cb`,
  `loop_combat_death_pending`, `loop_combat_aftermath_reset`, `LoopCombatDeathAudit`,
  `loop_combat_death_restart`, `loop_set_death_prompt_cb`. `LoopCombatResult` extended with
  `salvage_gate/salvage_ran/salvage` and `loot_swap_ran/loot_swap`. `battle.h/.c`
  `BATTLE_MSG_*` + `BattleState.last_shot_msg`, recorded by `battle_fire_shot_exec` from the
  resolved shot (`exited` → none).
- **Victory epilogue order (fixed):** `04F9` salvage gate/body (`183B:117C..124C`) runs
  **before** wrap-up/scrap and the `1251` tail (`094B` cash → swap tail → `D335=0` → heal sum/
  `1431:000A(0)`). Test-visible consequence: a salvage grant consumes the wreck marker, so
  wrap-up scrap then sees no wreck and awards no scrap.
- **Death/restart:** `[014A]` is the party-wipe finish; the battle clears it when the party dies
  (`1631:1A9F`/`1AE8:1BD7`/`1CD3:139A`). Natural/arena drivers now clear `g.w014A`/`bs.w014a`
  and latch the `0800:0496` prompt; staged HARNESS path keeps the old gate to preserve pins.
  `loop_run` runs the prompt after the synchronous BLD/combat stack returns, with live Yes/No
  key UI (default Yes): Yes → `0800:4DC7` + world render-state invalidation; No → `[0152]=1`.
  **M3.3a correction (M3.3c `23dd7e4`):** `0800:4DC7` DOES call `2DA8(4,1)` at `0800:4FF8`
  and `051B` at `0800:5094` (fn spans `0800:4DC7..5135`); restart = pre-2DA8 vector + 8 inline
  draws, then 2DA8's 8 draws + map staging, then 051B unit projection. M3.3a's "does not call
  2DA8(4,1) / no map re-stage" claim was wrong; see M3.3c below.
- **Presentation bridge (M3.3a HARNESS panel; corrected in M3.3b):** battle map/terrain + unit
  sprites at `(rel & 0x7F) << 3` (the `051B`/`2A93` formula) with `0E4B` windows (mech relX
  `0x0B..0x27`, infantry `0x0D..0x27`, relY `0..0x1A`/`0x18`), C620 fallback, messages/shot
  message record; M3.3a's panel/arms bars were audit-only HARNESS values (half armor 6, full
  14, heat `0x1E`→14, `0x0F`→7, empty structure 0) and are **not** part of the real combat HUD.
  **M3.3b correction:** the M3.3a screenshot label `PARTY WIPED` was a HARNESS string (whole-EXE
  search: not present in `UNBTECH.exe`); the real captured combat screen shows stacked windows 4/3
  with `Killed him!` and the command menu. M3.3a pins `S62_PANEL_FNV 0x1200A640`/`S62_REAL_FNV
  0x04B9A7F9` were for that HARNESS panel; M3.3b refreshed them to `0x19FE7E9E`/`0xCC4C1847`.
  **M3.3b landed (`771aa10`, 63 OK)** — exact HUD/effects below.
- **Tests/real play:** new group 62 `selftest_combat_presentation` — view draws/units/panel
  bars, twin determinism, position/message perturbation, NULL, C620 fallback, shot message,
  natural-encounter sink order `SETUP → ROUND n → outcome` and no-side-effect twins (record vs
  drawing sink identical RNG/credits/rounds/shots/wipe), death prompt Yes/No/Jason/Rex/`[01A8]`
  gate/closed/NULL default Yes/pending consumption, salvage ordering (gate 0xF, Yes 2 draws/
  grant/marker consumed, No 0 draws, scrap-before-loot in No case, credits = base + ledger tail,
  `15E6` swap tail), data-backed MAP1 battle frame; **62 OK** data/no-data; 61 prior groups/
  26 BLD replay pins/fresh pins unchanged (M3.3a HARNESS panel pins later refreshed by M3.3b).
  Real SDL (Xvfb): `--frames 120` title reaches INFOCOM
  phase; `--new-game --frames 120 --dump-fb` MAP1; `--encounter 0x1F` natural encounter
  presented map+units+panel+messages, party wiped at frame 37; `--death-answer no` exits,
  `--death-answer yes` restarts and runs 200 frames back on world map at `4DC7` cursor;
  deterministic across reruns; screenshots title/world/battle/after/restart captured.
- **HARNESS/OPEN at M3.3a (status after M3.3b):** exact HUD geometry/text/force/engage/weapon/
  armor names, fire stream, marker mask and path-glyph API **closed M3.3b `771aa10`**. Still
  OPEN: interactive player battle turns/orders (AI still drives battle); per-class sprite-id
  composition beyond stream+base (`1000:5EDB` base `0x68`/`6022` `0xFA`); beam/missile steppers;
  movement-path visuals (glyph API only; screen placement unresolved); ammo/heat status text; LoS
  display; combat ANM left-panel clips; `24F0/2556` outcome enum; room/dummy FX chain; arena
  death prompt while BLD active (split-mirror identity); weapon-swap menu geometry/`C6EB`;
  `183B:0660` presentation raw RNG draw (`&3` sbb/inc) + invasion-edge branch.

### M3.3b combat presentation HUD/effects — landed 2026-12-25 (`771aa10`, 63 OK)

- **Exact combat HUD geometry:** pinned 1E56 descriptor table (EXE `0x2B9B0`, fixture
  `TABLE_WINDOW_DESCRIPTORS`) gives window 4 = char `(1,1)` 11×11 → 88×88 px at `(8,8)..(95,95)`
  and window 3 = char `(1,13)` 11×11 → 88×88 px at `(8,104)..(95,191)`; confirmed against real
  320×200 capture `live-capture2/battle_menu.png` (two stacked boxes; top "Jason's / CHAMELEON",
  bottom command menu). `183B:000A` fills window 4 with force text then window 3 with the engage
  prompt; `183B:14C3` fills window 4 via `0DAB:18E8` and window 3 with the command menu.
  `loop_battle_view_draw` now draws these two exact windows via the existing text-window engine
  (clear + `1E56:03F5` + frame), the exact 10/8-item menu with `0B5E` XOR bar (record 3, colour
  `0x0E`), shot/crit messages and a fire-FX sprite from the exact stream. `LoopBattleViewAudit`
  adds `hud_fnv`, window rects, `hud_windows`, `hud_menu_items` (10 for party mech slots 0..3 else
  8), `hud_menu_sel`, `fx_sprite`. Bars remain computed for the audit only (M3.3a HARNESS panel
  bars are not drawn; real HUD has none in the capture).
- **Exact HUD text/APIs (`battle.h/.c`):**
  - `battle_setup_force_text(mechs, humans, out, cap)`: `"Attacking force:\r"` +
    `"<n> 'Mech[s] and\r"` (only when n>0; `mechs>1` adds `s` via `0800:2A69`/DS:0x51B) +
    `"<m> human[s]."` (`humans!=1` adds `s`; `0800:2A7E`/DS:0x51D `.`).
  - `battle_setup_text(id)` (`BATTLE_TEXT_ENGAGE/EVADE_FAIL/UNEASY/PRESS_KEY/ELUDED/NO_ESCAPE/ENGAGED`):
    exact DS strings `0x3428` engage, `0x343A` did-not-evade, `0x3452` uneasy, `0x050D` press-key,
    `0x3936` eluded, `0x3497`/`0x34B8` Jenner escape texts.
  - `battle_setup_engage(engage_yes, uneasy, rng, out)`: exact `183B:048A..04BE` gate; Yes = no
    draw; No = exactly one raw draw, `(draw&3)!=0` → evaded, else fight + did-not-evade text
    (independent Python `19FC` reference draws `0x88`, `0x7E`).
  - `battle_shot_text(msg)`/`battle_critical_text()`: exact DS bytes `"\rMissed!"`,
    `"\r\x06\rHit "`, `"\rKilled him!"`, `"\rCritical!"`; critical text shown only while
    `0x4586` is set at view time.
  - `battle_weapon_name(idx)` (DS:0x2ED8, 33×0x11 incl. `"Kick      "`),
    `battle_armor_type_name/max(…)` (DS:0x4DDB max, DS:0x4E8A names), `battle_hud_armor_text`
    (`"Ruined"` DS:0x1257), `battle_hud_party_text` (`pilot+"'s\r"+mech`, DS:0x121E).
- **Effects state (`battle.h/.c`):** `battle_fire_stream(step)` (DS:0x41D8 = `7C 7D 7C FF`,
  re-armed into `1F6[0x18]` at `1000:5FBB`); `battle_unit_blit_id(stream,target)` (stream + `0x68`
  acting `5E8F` / `0xFA` target `601E`); `battle_walk_draw_pass(pass, adapter)` (`TEST [bp-4],3`
  is Tandy-only `w4FBA==1`; EGA every pass); `battle_marker_frame(id,paint)` (`2A93` mask
  `(id&0x7E)==0x7C` XOR bit0 — only 0x7C/0x7D toggle); `battle_path_glyph(dx,dy)`,
  `battle_path_marker_width(slot)` (3 for slots 0-3/12-15 else 1; `183B:1774`),
  `battle_path_glyph_run(path_row,len,out,cap)` (DS:0x3B06).
- **No RNG/state behavior changed:** `battle_setup_engage` is a library function, not wired into
  `loop_run`; engine RNG/state unchanged. Screen pins refreshed because HUD pixels changed:
  `S62_PANEL_FNV 0x1200A640 → 0x19FE7E9E`, `S62_REAL_FNV 0x04B9A7F9 → 0xCC4C1847` (the
  CC4C1847 value supersedes the earlier inverted-map 55A6723B on 2026-12-27); group 63 uses
  `S63_PANEL_FNV 0x19FE7E9E`, `S63_REAL_FNV 0xCC4C1847`. Fresh pins
  `DE4150AE/89554320/96CB3402/7DF2D70B`, all 62 prior groups and 26 BLD replay pins unchanged.
- **Tests/real play:** new group 63 `selftest_combat_hud` (63 OK data/no-data): fire stream,
  marker frames, walk cadence, blit ids, path glyphs/run/cap/guards, force text cases + guards,
  engage Yes/No-evaded/No-not-evaded, uneasy/NULL, message bytes, weapon/armor tables, party text,
  HUD geometry `(8,8,88,88)/(8,104,88,88)`, 10 vs 8 menu, twins, message/crit perturbation, NULL,
  FX sequence `0x176,0x177,0x176,-1`, data MAP1 frame pins. Real SDL (Xvfb): `--frames 120` title→
  INFOCOM; `--new-game` MAP1; `--encounter 0x1F` shows two exact window frames + 8/10-item menu +
  map units + `Killed him!` in window 4, party wipe at 37 frames; `--death-answer no` exits,
  `--death-answer yes` restarts to world map (`Jason`, `C-Bills: 20`); two reruns byte-identical
  PPMs (md5 `715e7dbd…`). Gates: make/CMake 0 warnings, selftest 63 OK data/no-data, ASan/UBSan/
  LSan clean, combat_diff 209/209, ai_diff OK, full-loop strict 0/10, ledger 0/4, live_shots
  141/141 (4 notes/7 controls), fixture/BLD tools, diff-check.
- **HARNESS/OPEN:** panel background outside windows (`1F3D:06C3` border writer) = HARNESS fill;
  frame shape id 0 for windows 4/3 = HARNESS (only decoded combat frame call is window 6 at
  `183B:08BE`); menu default selection HARNESS; pilot vs mech name source uses one C name field
  (identity OPEN); force counts mapped from battle slots 12-15/16-23 to original story/record
  predicates; fire-FX descriptor art identity (`0x176/0x177`) and target selection for FX
  placement HARNESS; path-glyph screen placement not drawn (`2B87` coordinate space unresolved);
  walk stream contents runtime-populated; interactive player turns, ammo/heat status text, LoS
  display, combat ANM clips, `24F0/2556` outcome enum values, room/dummy FX chain, arena death
  prompt while BLD active, weapon-swap menu geometry/`C6EB`, `183B:0660` presentation raw RNG
  draw (`&3` sbb/inc) and invasion-edge branch remain OPEN.
- **Stale-doc corrections in this sync:** `PARTY WIPED` does not exist in `UNBTECH.exe`; the
  M3.3a screenshot label was HARNESS. 0x7C/0x7D toggle only (`(id&0x7E)==0x7C` does not match
  0x7E/0x7F). Walk 4th-pass gate is Tandy (`w4FBA==1`) only; EGA draws every pass. M3.3a panel
  bars were audit-only HARNESS.

### M3.3c full 0800:4DC7 restart correction — landed 2026-12-25 (`23dd7e4`, 64 OK)

- **Verified ASM/Reko (`reko/segments/UNBTECH_0800.asm`/`.c`):** `fn0800_4DC7` spans
  `0800:4DC7..5135`; after the pre-2DA8 state vector + 8 inline draws + UI/cursor staging it
  calls **`2DA8(4,1)` at `0800:4FF8`** (pushes 1 then 4) which consumes **8 raw draws** (NPC
  stock rows) and stages map state (`[0150]=0x55`, `D346=0`, block-grid ramp, map names/tables),
  then `207F:1DA8`/`1314`/`18EF`, slot zeroing (`40A6`/`409A` 0/0x10, `3978`/`396C` FF), then
  **`051B` at `0800:5094`** unit projection, then `[53D0]:0x64=0`, `[01A8]=0`, `[53B0]:398E=0`,
  `[53EC]:374A=0`, `[53D0]:0xFC=1`, `[014A]=1`. M3.3a's claim that `4DC7` does not call
  `2DA8(4,1)`/no map re-stage was false; the error was caught by the free bulk-evidence A/B
  test (Muse Ember flagged the doc-vs-Reko contradiction).
- **APIs (`loop.h/.c`):** `loop_restart_new_game` is now documented/kept as the **pre-2DA8**
  part (vector + 8 inline draws + slots/5094 writes; presentation UI skipped). New
  `int loop_restart_new_game_full(GameState *gs, BldState *bs)` runs the pre-2DA8 part then
  the `2DA8(4,1)` tail + `051B` projection via `loop_new_game_map` against the loaded world
  map/runtime (`loop_world_runtime()` now returns mutable `LoopWorldRuntime *`); missing
  map/runtime or NULL `bs` skips the tail/projection (guard) while the pre-vector always runs.
  `loop_death_prompt` Yes now calls `loop_restart_new_game_full`. Startup
  `loop_new_game_state` keeps its exact 273-draw pin (pre-vector 8 + 2DA8 8 + 48B7 1 after
  seed/dither; no double 2DA8).
- **Tests:** new group 64 `selftest_restart_4dc7` — NULL guard; missing-map pre-only + twin;
  MAP1 full restart with exactly 16 restart draws (`rng_after_restart 2A D1 C0`, after 2DA8
  `54 C0 A8`), `w0150=0x55`/`D346=0`, block-grid ramp/base/len 64, `pos_rec`/`pos_save`/
  `pos_397c=FF`/`pos_40aa=0x10` from independent draw/tail reference, 051B unit0 at
  `4004/4036/406A`, twins, startup 273-draw/state pins, death prompt Yes staged 2DA8 rows and
  block grid, real MAP1 data pin (loud skip without data); **64 OK** data/no-data; 63 prior
  groups/26 BLD pins/fresh pins `DE4150AE/89554320/96CB3402/7DF2D70B` and HUD pins
  `0x19FE7E9E`/`0xCC4C1847` unchanged. Gates green: make/CMake 0 warnings, ASan/UBSan/LSan,
  combat_diff 209/209, ai_diff OK, full-loop strict 0/10, ledger 0/4, live_shots 141/141,
  fixture/BLD tools, diff-check. Real SDL (Xvfb): `--new-game --encounter 0x1F --death-answer
  yes --frames 200` returns to MAP1 world at `C45/C019`; `--death-answer no` exits (frame 37).


### Fresh-new-game start correction (2026-12-27, 70 OK)

- World overlay/party + map staging fixes: `051B:068F` party layer `409A[4+i]+D55E[4+i]`
  (fresh descriptor `0xA6` 8×8 on-foot, not 0 Locust); exact `104E→2DA8(4,1)→1886→1314`
  order and exact 32B3/3D40 block refresh; SDL `2FE8:0` palette fold kept in-game.
- Live fresh frame matches 11:55 4-plane capture raw `FA1BAA06`/map `3622A872`/panel
  `A50BCF3D` and `map_mcp.png` mapped `3C775705`/map `20C3C435` 64000/64000. Pins map-only
  `DE4150AE`, overlay `89554320`, full `96CB3402`, panel `7DF2D70B`; real-map battle view
  pins `S62/S63_REAL_FNV = CC4C1847`, panel `19FE7E9E`.
- Corrected city passability: old straight 23L+89D blocks at prop 0x79; M3.2a fresh forced
  encounter places mask `00A40000`/91 draws/6 rejects but does not engage (rounds/shots 0).
  New group 70 `selftest_fresh_start` (70 OK data+no-data); see `docs/engine/viewport.md`.
