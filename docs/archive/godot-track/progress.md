# Rebuild Progress — Godot 4 + C#

> **ARCHIVED 2026-12-27 — historical Godot 4/C# track (frozen 2026-12-17).**
> This document is kept for provenance only. The active reconstruction is the C99 track:
> [`btech-c/PLAN.md`](../../../btech-c/PLAN.md), [`btech-c/README.md`](../../../btech-c/README.md),
> [`docs/WIP.md`](../../WIP.md). Relative links below were adjusted for the archive path.

> **STATUS 2026-12-17 — frozen Godot track; 2026-09-28 baseline below.** The active reconstruction
> is the **C99 track** in `btech-c/` — canonical plan [`btech-c/PLAN.md`](../../../btech-c/PLAN.md),
> status [`btech-c/README.md`](../../../btech-c/README.md), session ledger
> [`docs/WIP.md`](../../WIP.md). That track is gated by `--selftest` + the 209-record corpus
> (`combat_diff`/`replay_corpus` 209/209); Rings 0–5c are done (main loop, economy, tile/border,
> BLD core library, verified combat model v3 2026-12-16). The Godot matrix below is historical.

> Canonical rebuild progress/status. For the plan and gates see `docs/archive/godot-track/roadmap.md`.

> ⚠️ **HONESTY BANNER (2026-09-28).** The status below describes **code present in the tree**, not
> **verified behaviour**. The rebuild *reads original data files* but *re-implements* engine logic
> (BLD interpreter, dispatch, combat); it has **never been validated end-to-end** against the
> original. Combat, viewport and parts of the story state are approximations; unknown BLD opcodes are
> malformed operands (`0xF6`/`0xF7` were mis-sized until 2026-09-28); `Assets/Tilesets|Animations|Fonts`
> are empty. `README.md` §2 (status matrix) and
> §4 (known unknowns) are the authoritative honesty baseline. A "✅" here means **implemented,
> unverified**, unless a verification artifact is linked.

The old Java/Swing prototype was **deleted** — it was a hardcoded dead end. The active rebuild is
`BattleTechCHI/`, a Godot 4 + C# project (~4.9k lines, ~45 scripts under `Scripts/`).

---

## Honest status matrix

Legend: **✅** verified · **⚠️** partial/approximate/silent gaps · **❓** unknown/unverified · **❌** absent

| System | Reads originals | Behaviour matches original | Validation |
|---|---|---|---|
| BLD decrypt + cipher text | ✅ | ✅ (text) | ✅ BLD↔JSON round-trip byte-identical |
| BLD opcode interpreter (28 slots) | ✅ | ✅ operand sizes fixed; all slots handled; F6 = Yes/No | ❓ no E2E playthrough |
| `Fn1CD3` dispatch (47 cases) | ✅ | ⚠️ some cases approximate | ❓ |
| MTP map parse | ✅ | ✅ structure | ⚠️ not frame-diffed |
| ANM animation decode | ✅ runtime (PNG fallback) | ⚠️ | ❓; repo has **no ANM sheets** |
| ICN/CMP tiles | ❌ pre-converted BMP | — | `Assets/Tilesets/` empty |
| Save `GAME1–6` (**3913 B = 0x0F49**) | ⚠️ frozen `SaveManager` expects 4096 B and reads DS offset `0x0D30C` as file offset — broken | ❓ | ❌ round-trip not verified |
| Story state (`b0057` et al.) | ✅ reads | ❓ inferred | ❓ |
| Combat (to-hit, damage, AI, heat, ammo, fog) | — own logic | ❌ approximate | ❌ never diffed |
| Viewport / screen layout | — | ⚠️ approximate | ❓ no canonical struct |
| Sound / music | ❌ | ❌ | ❌ format undecoded |
| Map→BLD trigger mapping | ⚠️ partial | ❓ | trigger table not decoded |

---

## Implemented but unverified (do not over-claim)

- **Core**: game loop, 3-layer state machine, input, EGA palette, `StateManager`.
- **Maps**: `MapLoader` (MTP), `WorldMapView`/`LocalMapView`, `MapCursor`, `LocationMapper`,
  `DispatchTables`, fog/visibility — load real `.MTP`.
- **BLD**: `BldLoader` (frozen Godot decrypts raw 0xA0; corrected loader is 2-byte length prefix + payload raw[2:] copied to 3092:00A0, decrypted from loaded 0xA0 — C fixed, Godot frozen), `BldInterpreter` (28 opcode slots),
  `Fn1CD3Dispatcher` (47 cases), `CipherDecoder`, `DialogueBox`, `ShopScreen`, `ShopRegistry`.
- **Combat**: `CombatManager` (12-phase loop), `CombatResolver`, `AiController`, `CombatState`,
  `CombatView`, `CombatHUD`, `MechPortrait` — **re-implementation, not a verified port**.
- **UI**: `ViewportManager`/`ViewportRegion`, `AnmPlayer` (runtime ANM + PNG fallback), `BorderPanel`,
  `StartupSequence`, `StatsScreen`.
- **Data**: `GameState`, `WeaponData`, `ShopRegistry`, `SaveManager` (broken 4096-byte parser; shipped saves are 3913 bytes).

## Verified so far

- BLD ↔ JSON round-trip is byte-identical (`tools/bld/bld_json_converter.py`).
- Live emulator traces confirmed: game-state segment `0x2A0F`, combat segment `0x2A0F`,
  viewport tables at `0x3858`, input model (arrow keys; tile-triggered building entry), ComStar
  location/flow, cadet allowance behaviour.
- (These are **RE/runtime** verifications; they do **not** yet verify the Godot implementation.)

## Not implemented / not present

- Stock-market Godot UI (stock market runs through shop cases `0x06/0x07/0x08/0x0C`; `0x2A/0x2B` are THEATER/TRAINING-only position save/restore — historical Godot track frozen).
- Tech / `BTSTATS` screen; full equipment management UI.
- Endgame `WINSCENE` / `ENDMECH` / `TINYLAND`.
- Sound/music; combat VFX.
- Tilesets, animations and fonts as assets (`Assets/Tilesets|Animations|Fonts` empty).
- End-to-end playtest and differential parity harness (`track 3`).

## Current focus

Close the RE blockers B1–B11 (`docs/archive/godot-track/roadmap.md` §2), then build the **differential-validation
harness** (Track 3) before any feature polish.

---

## Project structure (current)

```
BattleTechCHI/
├── project.godot
├── run.sh / build.sh
├── Assets/                  # 15 map PNGs, 44 mech sprites, 9 screens; tilesets/ANM/fonts EMPTY
├── Scripts/
│   ├── Core/                # GameLoop, StateManager, InputHandler, SaveManager
│   ├── Data/                # GameState, CipherDecoder, WeaponData, ShopRegistry, DataModels
│   ├── Maps/                # MapLoader, TileManager, WorldMapView, LocalMapView,
│   │                        # LocationMapper, DispatchTables, RleDecompressor, MapCursor
│   ├── BLD/                 # BldLoader, BldInterpreter, Fn1CD3Dispatcher
│   ├── Combat/              # CombatManager, CombatResolver, AiController, views, MechPortrait
│   └── UI/                  # ViewportManager, BorderPanel, AnmPlayer, ShopScreen,
│                            # DialogueBox, StartupSequence, EgaPalette, StatsScreen
├── Runner/                  # Console test harness (standalone)
└── Scenes/                  # Main.tscn
```

Data-driven principle (intended): maps from `.MTP`, dialogue from `.BLD`, animations from `.ANM`,
saves from `GAME*` — all decrypted/decompressed from `original/` at runtime. **Status: partially true**
(BLD/MTP yes; ICN/CMP pre-converted; ANM falls back to missing PNGs).
