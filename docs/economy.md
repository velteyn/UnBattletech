# Economy & Stock Market (ComStar) — live-verified (consolidated 2026-12-17)

> Canonical economy doc. First live validation 2026-10-14 (walked (34,12)→ComStar (51,10),
> traded, viewed prospectus); full transaction matrix + growth-tick gate decoded 2026-12-14/15.
> Memory via game-state segment `0x2A0F` (credits cross-checked with `bt_read_credits`).

## Model at a glance

- **ComStar transactions (live 2026-12-14, fresh boot):** all three stocks — DefHes (`D374`),
  NasDiv (`D378`), BakPhar (`D37C`) — buy and sell at **1 cr per unit**, with exact
  credits/holdings conservation (wealth stayed 50 across the whole matrix). No per-share price
  other than 1 cr was observed. Overbuy clamps 99 → available cash (`You don't have that much,
  but you invest all that you do have.`); oversell clamps 99 → held (mirrored sell message).
  Broke-buy and wrong-stock-sell gates; buy picker defaults DefHes (row 0), sell picker defaults
  NasDiv (row 1). Transaction-screen `C-bill account:` is an entry-cash snapshot (not re-rendered
  after debit); the left-panel `C-Bills:` is live; `Stock account:` is holdings at screen entry.
  All three prospectuses exist; `COMSTAR.BLD` drives the market through shop cases
  `0x06/0x07/0x08/0x0C` with a stock strategy.
- **Stock holdings/value change tick (the economy block, `0800:037A-0448`):** on `D323` wrap,
  only while `bD310 == 0` (pre-invasion; `D310`=`D30C[4]` invasion flag set by `0FDC:0629` mission grading — old "world-map active/writer 0FDC:1075" claim corrected M3.1 `5ff15cd`), with `wealth >= threshold`
  (threshold word `D340:D33F`: **50** at new-game init, **3000** in the GAME5 save):
  for each stock `i=0..2`, `cx = RNG_draw & mask[i]` where masks at `[0x3858:0x2A2]` =
  `{255, 7, 1}`; if `cx != 0`: `holdings[i] = holdings[i] * 100 / divisor[i]` where divisors at
  `[0x3858:0x2A8]` = `{96, 90, 48}`; if `cx == 0`: `holdings[i] = holdings[i] * divisor[i] / 110`.
  BakPhar (`i=2`) additionally `>>= 2` when its high word is nonzero or low word > 18000.
  Live: NasDiv `16451 → 18278` = exact ×100/90 on GAME5 load-window ticks, credits untouched.
  The complementary branch for `wealth < threshold` adds the +15 cr allowance instead
  (new-game credit init = 20; cap 50).
- **Not a per-share price update:** the `D390` 8×26 B table (`Price/PC/DF1/DF2/Trend/Flag`) is
  shared scratch seeded by spawn/loader flows (`0800:30E6` RNG loop, the `2DA8` tail,
  `0FDC:0D49`); it was byte-identical across fresh boots (Price `0x0C20/0x0C45/0x0C0F`, PC
  `0xC02C/0xC014/0xC06D`, Trend `0x63/0x51/0x35`) and did not move on ComStar entry or trades.
  The old attribution of F5 cases `0x2A/0x2B` to ComStar stock init/refresh is **wrong**:
  `0x2A` fires only in THEATER.BLD (position save + scratch seed), `0x2B` only in TRAINING.BLD
  (entry-0 refresh); neither runs in ComStar. Open questions are listed at the end.

## Verified live memory map (segment `0x2A0F`)

| Addr | Size | Content (observed) |
|------|------|--------------------|
| `D370` | u32 | Credits (50 → 25 → 14 → 20 across the session; purchases exact) |
| `D374` | u32 | **DefHes holdings** (25 after buying 25; buy/sell-tested) |
| `D378` | u32 | **NasDiv holdings** (5 after buying 5) |
| `D37C` | u32 | **BakPhar holdings** (tested live 2026-12-14: 0→1→0) |
| `D390` | 8×26 B | Shared per-slot table (stride `0x1A`): `Price(w+0) / PC(w+2) / DF1(w+4) / DF2(w+6) / Trend(b+8) / Flag(b+9)` + 16 zero bytes. Rows 0–2 = the three stocks; rows 3–7 = scratch/other (e3==e0 copy, e7 has live `FF FF FF FF 01 00` tail) |
| `D55D` | 12+ B | Finance block: mostly zero; byte +5 = 150 (`0x96`), byte +14 = 146 (`0x92`) — stable, meaning open |

Observed rows 0–2 (stable across 30+ min — **no tick while inside ComStar**; the growth branch runs only when `bD310==0`, i.e. pre-invasion):

| Stock | Price | PC | DF1 | DF2 | Trend | Flag |
|-------|-------|----|-----|-----|-------|------|
| DefHes | `0x0C20` | `0xC02C` | same | same | `0x63` | 0 |
| NasDiv | `0x0C45` | `0xC014` | same | same | `0x51` | 0 |
| BakPhar | `0x0C0F` | `0xC06D` | same | same | `0x35` | 0 |

## Buy/sell flow (observed UI)

ComStar → Inspect accounts → account screen (balance + `Current investments` list) →
Change investments → Buy/Sell/Cancel → stock picker (DefHes/NasDiv/BakPhar) →
`Invest how much?` (digit entry) → confirmation (`You have invested a total of N… balance… N`).
Purchases debit credits exactly (50−25=25, 19−5=14). Prospectus per stock = flavor text +
assets/liabilities ratio (DefHes 2.19) — no price shown.

## C99 reconstruction: interactive ComStar fixed (2026-12-27j, 76 OK)

The real key path (`COMSTAR.BLD` entered from MAP1, `wait_hold=1`) previously could not choose
arbitrary stocks or type a quantity: `bld_disp_stock` called the synchronous menu/number
callbacks inside F5 dispatch (`menu_cb` returned the current row, `number_cb` was
`bld_number_headless` returning 0). The whole ComStar flow is now blocking/resumable:

- **Stock picker (F5 0x07/0x08, `bld.c`):** `bld_stock_begin_prompts`/`bld_stock_after_menu`/
  `bld_stock_finish` split the 1CD3 body; in `blocking_ui && resumable_active` the dispatch
  returns wait and stages `BldState.stock_wait = BLD_STOCK_WAIT_MENU7` rather than answering
  immediately. `menu7` is the shared 1E56:0B5E record (row 0/1/2 = DefHes/NasDiv/BakPhar) also
  used by COMSTAR's Buy/Sell/Cancel and prospectus menus, so its confirmed selection persists
  exactly as original: Buy starts row 0, Sell starts row 1, and picking a stock changes the
  next shared-menu initial row. `bld_stock_continue_menu` validates the row, runs the sell
  zero-holding guard (`You can't sell any stock you don't own!`), prints the prompt/account
  line (using the live window left X in `draw_col`) and starts `BLD_STOCK_WAIT_NUMBER`.
- **Quantity editor (`1543:0CDE`, `bld.c` + `loop.c`):** `bld_stock_number_key` implements
  the verified raw-key semantics (Enter accepts; digits append while length < 7 with
  leading-zero collapse; ESC resets `"0"`; Backspace truncates including to empty; other keys
  ignored) and `bld_stock_finish` applies the u32 credit/holding clamp, zero-qty message,
  holding/credit transfer, confirmation print and `BLD_UI_1631_1FDF`. The loop stages
  `LOOP_BLD_PAUSE_STOCK_MENU` / `LOOP_BLD_PAUSE_STOCK_NUMBER`, renders each pass at the saved
  window cursor with `text_03f5_len` (fg 2, or 1 on adapter 0) and erases the 1F3D:01FB band
  via new `text_fill_rect_1fb` using the live window geometry (`num_col_base`/`num_row_base`/
  `num_width`/`num_rect_*`). Legacy `blocking_ui == 0` callers (26 BLD replay pins, hub
  scripts) keep the synchronous `menu_cb`/`number_cb` path unchanged.
- **Live screen/state fixes found during the audit:** `bld_event_bridge` now mirrors the live
  window cursor/geometry into `BldState.text_x/text_y/num_*`/`draw_col` after FE/FD/F0/03F5
  events, so F5 0x06 holding rows use the live `text_y` (value at row 5 after row-4 name+CR)
  and the account label draws at window6 col 14 instead of col 0; `BLD_EV_UI 1631:1FDF`
  redraws the left-panel C-Bills field from the live session credits; `world_bld_return`
  syncs credits/holdings (`state[0x68+4i]`) back into the persistent game state; SDL maps
  Backspace/Escape/numpad digits (ESC is the original numeric reset, no longer a global quit).
- **Real play verified (Xvfb/SDL, 2026-12-27j):** MAP1 33 Right + 5 Up reaches the ComStar
  prompt; Return enters and shows entry menu 0x0A; Inspect accounts story/key → account
  screen → Buy picker (three stocks) → typed `1,2,Backspace,0` = 10 NasDiv → confirmation
  “You have invested a total of 10 in NasDiv…balance 10”; left C-Bills 35→25 while stale
  `C-bill account: 35` stays; second buy tested `9,9,Escape,4` = 4 BakPhar (C-Bills 25→21);
  sell picker defaulted to NasDiv row 1, `3` sold (C-Bills 21→24); account screen listed all
  holdings. **New group 76** `selftest_comstar_interactive` covers entry/talk/account/menu7
  shared selection/3 stocks/wrap/digits/Backspace/ESC/7-digit/leading zeros/overbuy clamp/
  broke gate/wrong-stock sell/zero sell/prospectus/panel refresh/exit sync. Legacy 26 BLD pins
  and groups 1-75 unchanged; all gates green.

## Case-code findings (corrects the rebuild model)

- **F5 `0x2A` fires ONLY in THEATER.BLD (`0x467`), `0x2B` ONLY in TRAINING.BLD (`0x1674`)**
  (decrypted-stream sweep of all 26 BLDs). COMSTAR.BLD emits `0x06/0x07/0x08/0x0C` — the stock
  buy/sell runs through the *shop* cases with a stock strategy, not through `0x2A/0x2B`.
- **Case `0x2A` code** (`1CD3:151A`, `UNBTECH_1CD3.asm:2214`): 8× loop — save cursor to
  `0x4024/0x4056` words, seed `[SI+0xD390]=cursorX`, `[SI+0xD392]=cursorY`,
  `[SI+0xD399]=i`, `[SI+0xD398]=0x77`; **single** `cursorY++` after the loop. (Shared
  position-save + scratch seed — in THEATER context, not ComStar-specific.)
- **Case `0x2B` code** (`1CD3:157E`): entry0-only refresh from source tables
  (`[4572]→D390`, `[45A4]→D392`, `[4564]→D394`, `[4596]→D396`, `0x70`→D398, `0xFF`→D399).
- **Neither ran this session** (no theater/training visits) — yet the table held structured,
  *varying* prices/trends. True seeders live in the spawn/loader flows: `0800:30E6` RNG loop
  (`[D399]=1`, trend=`(RNG&7)<<4 | table3768[RNG]`, DF1 from `[53CA]:0x4564` indexed by the
  RNG-derived value), the `2DA8`-tail source-table Price/PC/DF writes (`[53CA]:0x4564`,
  `[53CC]:0x4596`, `[4572]`-family), the `0FDC:0D49` position-copy loop. The region is
  **shared scratch**, not a stocks-only table — the stock UI just reads rows 0–2.
- Consequence: **trend bytes are RNG-seeded, not visit markers** (`0x63/0x51/0x35` observed;
  never `0x77`/`0x70` this session). DF1/DF2 are independent source-table words (row e4 proves
  it: `DF1=0x0C11 ≠ Price 0x0C66`); rows 0–2 coinciding is source-table content, not aliasing.

## Cadet allowance tick (decoded 2026-12-11)

`fn0800_29F5` composes the 16-bit threshold `ax = bD33F | (bD340 << 8)`;
`fn0800_4DC7` (new-game path) inits `bD33F = 0x32`, `bD340 = 0x00` (= 50).
Each tick compares wealth `= tD370 + (tD37C + (dwD374 + dwD378))` (credits +
all three holdings) against the threshold; if wealth is lower, `tD370 += 0x0F`
(+15 cr). So the allowance fires while total wealth (not just credits) stays
under the threshold — this is the decoded form of the +15 rule
(story-system §17.11). Machine-verified 2026-12-15 (r2 disasm at image
0x329-0x37A): both gates require `bD310 == 0` (`JNE` skips), compares are
unsigned and complementary (allowance iff wealth < T, growth iff wealth ≥ T).
`bD310` has exactly one writer in the image: mission grading `0FDC:0629` (`r2 0x8ABE`) sets it
=1 when `[3772]` is armed (`D311=1` when `C724!=0xFF`), so the gates open only **PRE-INVASION**
(boot/title/load windows before the invasion; old "`0FDC:1075` world-map entry" label was wrong,
corrected M3.1 `5ff15cd`). The
threshold word is SAVE-DEPENDENT: 50 at init, `0x0BB8` = 3000 in the GAME5 save
(the progression writer is unmapped) — which dissolves the 2026-12-14
"growth at wealth 16508 >> 50" contradiction (16508 ≥ 3000: growth side;
observed during load-window ticks). Re-verified against a live tick before
wiring into the rebuild (threshold source `bD33F/bD340` is written once at
new-game; mid-game writes, if any, are open).

## Stock holdings change tick (`0800:037A-0448`, decoded 2026-12-15)

This is the stock-market movement branch in the same `D323` economy block as the allowance tick.
Machine-decoded gates (r2 disasm at image `0x329-0x37A`):

- `D323` wraps 0 → 0xFF (DEC each loop pass, never reloaded); at the wrap:
  - if `bD310 == 0` and `wealth < threshold` → allowance `+15` to `D370` (and credit format via
    `fn1631:1FDF`).
  - if `bD310 == 0` and `wealth >= threshold` → growth loop below. If `bD310 != 0` both passes
    are skipped (single writer `0FDC:0629` mission grading sets `D310=1` at invasion, so only
    pre-invasion boot/title/load windows run the block; corrected M3.1 `5ff15cd`).
- Wealth = `D370 + D374 + D378 + D37C` (32-bit); threshold = `D340:D33F` (50 at init; 3000 in
  GAME5). Growth math lives in the main segment `[0x3858]` tables, not `0x2A0F`:
  - masks at `[0x3858:0x2A2]` (word array, indexed `i*2`): **255 / 7 / 1**;
  - divisors at `[0x3858:0x2A8]` (word array, indexed `i*2`): **96 (DefHes) / 90 (NasDiv) /
    48 (BakPhar)** — the "ticker divisors".
- Per tick, for each stock `i = 0..2` (one RNG draw each):
  ```
  cx = RNG_draw() & mask[i]
  if (cx == 0): holdings[i] = holdings[i] * divisor[i] / 110
  else:         holdings[i] = holdings[i] * 100 / divisor[i]
  if (i == 2 && (high_word(holdings[2]) != 0 || low_word(holdings[2]) > 18000)):
      holdings[2] >>= 2        # 3D6C -> 3EC4, shift count 2
  ```
  The multiply/divide wrappers are generic 32-bit math (`207F:3D1C` multiply, `207F:3D44`
  divide) — not stock-specific.
- **Live confirmation (2026-12-14, GAME5 save):** walking/loading with untouched credits showed
  NasDiv `D378 16451 → 18278`, exactly ×100/90 (the NasDiv divisor), i.e. the `cx != 0` path;
  finance byte `+14` also changed `146 → 0`. On fresh boot the allowance branch ran while
  wealth was below the 50 threshold (init 20 → 35 → 50); at the 50/50 boundary the allowance is
  skipped (condition is strict `wealth < threshold`), and the growth branch on zero holdings
  leaves them zero.
- **Not the same as the `D390` rows:** this loop mutates the three holdings words `D374/D378/D37C`,
  not the `D390` table rows (`Price/PC/DF1/DF2/Trend/Flag`). `D390` rows are seeded by
  spawn/loader flows (`0800:30E6` RNG loop, `2DA8` tail, `0FDC:0D49`). The stock-trade UI charged
  flat 1 cr/unit in all observed transactions; the `D390` Price field (~3100) is *not* a per-share
  price on those screens.
- **Open:** `T 50→3000` progression writer; `D378 14806→13326` mid-session dip (credits untouched;
  needs controlled battle pre/post reads); exact growth-tick timestamp during loading/ComStar
  era; whether any pre-invasion flow rewrites `D390` rows mid-game.

## Movement-script consumer (decoded 2026-12-11, `fn0800_24C2`)

Consumes the `0x2A`-saved bytes (`D398/D399`, see Case-code findings): on
`aD399` countdown expiry, `(aD398 >> 4)` indexes the coordinate tables
`[0x53CA]:0x4564` / `[0x53CC]:0x4596` → stores current position into the unified
`pos_4004[0x10+i]`/`pos_4036[0x10+i]` and its aliases `pos_4014[8+i]`,
`pos_4046[8+i]`, `pos_save_x/y[i]` (the old `0x4024/0x4056[i]` address is the same
memory as `4004/4036[0x10+i]`); then re-arms with `RNG & 0x1F` and on arrival shifts
`aD398 = (old << 4) | [table3768]:[old&7]`, destination `w4/w6` = entry `lookup[old&7]`
of `4564/4596`. So **D398 high nibble = destination/waypoint index, low nibble =
map-local cell index; D399 = countdown/activity (051B draws NPC only while b9==0)**.
The else branch does cursor-window comparison and calls the ported `1631:0006` path
step (`loop_world_move_0006`) with signed dx/dy thresholds and occupancy blockers;
see `docs/world-map.md` §18 (2026-12-27f). Directly relevant to scripted staging
(`docs/tools/staging-triggers.md`): this is the consumer that turns the
scripted bytes into map movement.

## Historical rebuild notes (frozen Godot track; superseded in C99)

The old notes that `SavePositions` incremented `CursorY` per iteration, `RestorePositions`
invented PRNG fluctuation, and holdings were unmodelled referred to the frozen Godot
prototype. The active C99 track already has the verified behavior: case `0x2A` increments
cursorY once after the 8-record loop, case `0x2B` copies source words/markers with no RNG,
holdings are u32 `state[0x68+4i]` (`D374/D378/D37C`), and cases 0x07/0x08 now run the
blocking interactive stock picker/0CDE editor described above (groups 55/76).

## Open questions

- **Threshold progression writer (`50 → 3000`)** — the `D340:D33F` word is written once at
  new-game init (`0x32`, 50); GAME5 save carries `0x0BB8` (3000) but the scripted writer is unmapped.
- **`D378` dip** — NasDiv `14806 → 13326` observed mid-session with credits untouched; needs a
  controlled battle with pre/post holding reads.
- **ComStar-era growth timestamp** — growth was observed on GAME5 load/pre-invasion ticks (`D310==0`); exact
  moment during loading/menu not logged.
- **Historical −6/+6 anomalies** — one occurrence each inside heavy menu-wandering windows; never
  under isolation, never idle-flat; both +1s were explained as misnavigated sells. Per-keystroke
  isolation (fresh-boot read after every key) is still open; no SUB-6/ADD-6 path exists in any
  segment; candidates are an unseen menu side effect or an emulator glitch.
- **Finance block `D55D`** — byte `+5 = 150`, `+14 = 146` (stable; `+14` cleared `146 → 0` during
  the GAME5 growth tick); meaning unknown.
- **`D390` rows** — identities of the `Price`/`PC`/`DF1`/`DF2` source tables; roles of rows 3–7;
  whether a mid-game/pre-invasion flow can refresh them (0x2A/0x2B are not ComStar; ComStar entry
  produced zero diffs).
- **`fn0DAB_094B` pocket loot (decoded 2026-12-19)** — victory tail `183B:1251`; scans slots
  4..11, returns if all `393C`/`3954` markers zero; N=count of `3954` markers; draws exactly N
  raw RNG (`(raw&0xF)+3`, 0 draws when N=0), floor 2 is reachable at N=0 (credits += 2 with no
  draw), adds sum to `D370` (`+=`, not a deduction). See `combat-system.md` §20.3d/§25.6.8.
- **Save↔DS layout mapping** — GAME5 holds a real NasDiv portfolio (16451); map save fields to
  live `D370/D374/D378/D37C/D390/D55D` for round-trip verification.
- **Rebuild status:** the historical Godot-track items (`0x2A`/`0x2B`/holdings) are closed in
  the C99 track; interactive ComStar stock selection/quantity is closed by group 76 (see
  “C99 reconstruction: interactive ComStar fixed” above).

## Session 2026-12-14 — full transaction matrix on fresh boot (all @1cr, flat in/out)

Fresh boot → adapter 3 → ComStar via table-staging (unit0 := slot-2 words
`0x0C66/0xC014`, `0x406A[0]=1`, step E; `wD55C` fired first try). Every trade below
read back from `D370/D374/D378/D37C` immediately after confirm — wealth stayed
exactly 50 through the whole matrix (conservation: every credit accounted for).

- **Buy 5 DefHes:** 50→45, D374 0→5. **Sell 5:** 45→50, D374→0. Exact, no fee.
- **Buy 1 NasDiv:** 50→49, D378→1. **Sell 1:** 49→50, D378→0. Symmetry holds —
  all shares cost/redeem **1 cr**; no price movement in either session.
- **Overbuy clamp:** asked 99 with 50 cr → filled 50 (credits 0, D374 50) with
  `You don't have that much, but you invest all that you do have.` + normal
  confirm. No error path — clamp, not reject.
- **Broke gate:** Buy with 0 cash → `You need some cash in your C-bill account
  before you can buy stock.` (no picker at all).
- **Wrong-stock sell:** `You can't sell any stock you don't own!` (selling
  NasDiv at 0 holdings). Sell picker **defaults to NasDiv (row 1)** while Buy
  defaults to DefHes (row 0) — the asymmetry that produced the earlier +1
  misnavigation sells.
- **Bottom-line model (kills the wealth-display theory):** `C-bill account: N`
  on buy/sell screens is an **entry-cash snapshot, not re-rendered after the
  debit** — buy-5 shows 50 while live C-Bills reads 45; overbuy shows 50 vs 0;
  NasDiv buy shows 50 vs 49; NasDiv sell `Stock account: 1` vs live 0 (4
  independent stale reads). Left-panel `C-Bills:` is live. Same-label account
  screen top (`C-bill account: 0` at 0 cash) is live — two different render
  paths, one stale (transaction screens) one live (account screen).
- **`Stock account: N`** = per-stock holdings at screen entry (50/5/1 observed).
- **Fresh-boot determinism:** Price `0x0C20/0x0C45/0x0C0F`, PC
  `0xC02C/0xC014/0xC06D`, Trend 99/81/53, `D55D` (+5=150, +14=146), threshold
  `D33F/340` = 50 — **byte-identical to the Oct-14 session**. Table seeding is
  deterministic per fresh boot, not visit-driven.
- **Prospectuses:** all three screenshotted (`comstar_prospectus` DefHes,
  `comstar_prospectus_nasdiv`, `comstar_prospectus_bakphar` under
  `/mnt/data/opencode/renders/`) + BLD text blocks mapped in
  `json/COMSTAR.BLD.json` (Defiance ~122–173 incl. ratio 2.19, Nashan ~179–212,
  Baker ~222–252). Prospectus dismiss (Space) returns straight to the account
  menu. Confirm wordings: buy `You have invested a total of N in X…balance…N`,
  sell `You have sold a total of N at X stock…balance…0`.
- **BLD wiring:** `06` after both `bill ceeownt:` and `Current investments:`
  labels (credits + list), `07` buy / `08` sell, `0c` close; `JUMP_INDEXED`
  menu `0x0B` = Change/Review/Leave (targets `034A/038A/08D6`), `0x07` =
  Buy/Sell/Cancel (targets `0380/0385/02CD`). Exit via Leave ComStar → map.
- **Tooling caution:** BDA-held keys can auto-repeat (one Down double-stepped
  DefHes→BakPhar past NasDiv); single keys + screenshot verify each step.

Trade prices observed were flat **1 cr/unit** for all three stocks; the stock-change tick is
described in **Stock holdings change tick** above. See **Open questions** for what remains.

## Session 2026-12-14 (ComStar matrix closed: BakPhar + oversell clamp; growth tick)

Fresh boot (init 20 + 2 ticks → settled 50, wealth-capped ⇒ tick-free session):
- **Buy 1 BakPhar @1cr:** 50→49, D37C 0→1. **All three stocks confirmed @1cr**, symmetric.
- **Oversell clamp:** asked 99 with 1 held → filled 1 (49→50, D37C→0) with
  `You don't have that much, but you sell all that you do have.` + normal sell confirm.
  Mirrors the overbuy clamp message. No error path — clamp, not reject.
- Stale bottom-line now 5× independent (buy-5 50/45, overbuy 50/0, NasDiv buy 50/49,
  NasDiv sell 1/0, BakPhar sell 1/0): `C-bill account:` = entry-cash snapshot,
  left `C-Bills:` live. `Stock account:` = per-stock holdings at entry.
- Sell picker defaults NasDiv (row 1), Buy defaults DefHes (row 0) — re-confirmed.
- Flat in/out: 50/0/0/0. Emulator paused on MAP1 outside ComStar.
- **Growth tick (GAME5 save, same day):** NasDiv `D378 16451 → 18278`, credits untouched,
  finance byte `+14 146→0` — exact ×100/90 (NasDiv divisor). Resolved 2026-12-15: the
  threshold word is save-dependent (50 init, **3000** in GAME5), so `16508 ≥ 3000` is the
  growth side, and the `bD310 == 0` gate means it fired on load/pre-invasion ticks, not on the
  post-invasion map. Full formula/gates: **Stock holdings change tick** above. GAME5's 16451 NasDiv is a
  legitimate mid-game portfolio (D374/D37C stayed 0/0 through battles/walks).
