# Economy & Stock Market (ComStar) — live-verified 2026-10-14

> First end-to-end live validation (Spice86 + PNG screenshots): walked (34,12)→ComStar (51,10),
> entered, bought 25 DefHes + 5 NasDiv, viewed prospectus, changed settings, exited, re-entered.
> Memory via game-state segment `0x2A0F` (credits cross-checked with `bt_read_credits`).

## Verified live memory map (segment `0x2A0F`)

| Addr | Size | Content (observed) |
|------|------|--------------------|
| `D370` | u32 | Credits (50 → 25 → 14 → 20 across the session; purchases exact) |
| `D374` | u32 | **DefHes holdings** (25 after buying 25; buy/sell-tested) |
| `D378` | u32 | **NasDiv holdings** (5 after buying 5) |
| `D37C` | u32 | **BakPhar holdings** (0, untested — presumed by symmetry) |
| `D390` | 8×26 B | Shared per-slot table (stride `0x1A`): `Price(w+0) / PC(w+2) / DF1(w+4) / DF2(w+6) / Trend(b+8) / Flag(b+9)` + 16 zero bytes. Rows 0–2 = the three stocks; rows 3–7 = scratch/other (e3==e0 copy, e7 has live `FF FF FF FF 01 00` tail) |
| `D55D` | 12+ B | Finance block: mostly zero; byte +5 = 150 (`0x96`), byte +14 = 146 (`0x92`) — stable, meaning open |

Observed rows 0–2 (stable across 30+ min — **no tick** while inside):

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
`bD310` has exactly one writer in the image (`0FDC:1075` sets =1 on world-map
entry), so the gates open only PRE-ENTRY (boot/title/load windows). The
threshold word is SAVE-DEPENDENT: 50 at init, `0x0BB8` = 3000 in the GAME5 save
(the progression writer is unmapped) — which dissolves the 2026-12-14
"growth at wealth 16508 >> 50" contradiction (16508 ≥ 3000: growth side;
observed during load-window ticks). Re-verified against a live tick before
wiring into the rebuild (threshold source `bD33F/bD340` is written once at
new-game; mid-game writes, if any, are open).

## Movement-script consumer (decoded 2026-12-11, `fn0800_24C2`)

Consumes the `0x2A`-saved bytes (`D398/D399`, see Case-code findings): on
`aD399` countdown expiry, `(aD398 >> 4)` indexes the coordinate tables
`[0x53CA]:0x4564` / `[0x53CC]:17814` → writes arrival `0x4024/0x4056[i]`
(combat-map X/Y); then re-arms with `RNG & 0x1F` and shifts
`aD398 = aD398 << 4 | [table3768]:[RNG&7] + 14184`. So **D398 high nibble =
destination index, low nibble = direction/step; D399 = countdown**. The else
branch does nibble-masked cursor rounding (`tA44B & 0x0F70`, `tA44D & 0xF070`
via `fn0800_191B`). Directly relevant to scripted staging
(`docs/tools/staging-triggers.md`): this is the consumer that turns the
scripted bytes into map movement.

## Rebuild bugs filed (not fixed)

1. `SavePositions` (case `0x2A`) does `CursorY++` **per iteration** — original increments **once**
   after the loop (cursor drifts +7 in the rebuild). Also misattributes the case to ComStar.
2. `RestorePositions` (case `0x2B`) invents a PRNG fluctuation — original copies the four source
   words + `0x70`/`0xFF` markers. Also misattributed (TRAINING-only F5).
3. `StockEntry` model (Price/PC/DF1/DF2/Trend/Flag + 16 pad) matches the live 26 B layout,
   but holdings (`D374/D378/D37C`) are not modelled at all — the buy/sell strategy needs them.

## Open / next

- ~~One-time −6 credits charge (terminal/prospectus fee?) + irregular +6 allowance tick~~ →
  story-system §17.11 has the +15 rule (wealth < 50, 256-pass countdown). Micro-adjustments
  resolved 2026-10-14: both **+1s were the operator's own misnavigated sells** (reproduced:
  unintended Sell-confirm = credits +1 with DefHes −1; isolated sells exact). **−6 and +6 stay
  unexplained**, one occurrence each inside heavy menu-wandering windows — never under isolation,
  never while idle-flat (6–10 min). Partial execution 2026-12-14: fresh-boot session with a
  credit+holdings read after EVERY confirm across a 10-trade matrix (buy/sell/clamp/gates) —
  wealth conserved at exactly 50 throughout, −6/+6 unobserved. Per-keystroke granularity (the
  decisive isolation for menu-wandering side effects) is still open. Ruled out: timers,
  invest-cancel, prospectus, esc, torn reads
  (doubled reads stable), allowance. No SUB-6/ADD-6 credit path exists in any segment (known fees:
  4/9/320/12C/C8). Candidates: (a) unseen menu side effect, (b) Spice86 glitch (cannot rule out —
  but with both +1s explained, no confirmed glitch instance remains). Remaining isolation:
  fresh-boot session with a credit read after EVERY keystroke (per-keystroke granularity —
  today's matrix read after every confirm, not every key).
- **Per-keystroke watch resumed 2026-10-14 (3 clean samples):** from the live ComStar
  session (credits=22, DefHes=23/NasDiv=5/BakPhar=0, wealth=50 = allowance cap,
  stock table + finance block byte-identical to the earlier session) sent
  ESC, Up-arrow (`0x4800`), Space (`0x3920`) — one key per ~4 s window with a
  credits+holdings+table snapshot after each. **All three: 22→22, holdings
  23/5/0 unchanged, table + cursor (23,7) + mode-13h screen unchanged.**
  Keys consumed but ineffectual — parked-screen signature (same as the boot-wall
  note, but with a loaded game state). No blind key-guessing beyond this: further
  probes need the screen identified first (text-mode decode or BLD/room state),
  since Enter/Space/Y on a sell-confirm is exactly the +1 misnavigation path.
- **Parked screen identified 2026-10-14 (framebuffer PNG via `bt.py png`):**
  world-map SPACE menu with **Load Game highlighted** + failure dialog
  *"Load game failed! File Game6 not found. Press a key."* (top-left log showed
  4× "South" — the party walked south before opening the menu). So the previous
  session tried the §8 Load-Game route on **slot 6, which has no file**
  (only GAME1/GAME2 enabled; GAME3..6 `.disabled`). Dismissing the dialog with
  Space (bt.py BDA-ring path) returned to the world map (Jason panel,
  C-Bills 22) costing nothing: credits 22, holdings 23/5/0 intact.
  Tooling note: the 3 earlier MCP key probes (`bt_press_escape`/`bt_inject_key`)
  showed no screen change while the bt.py pause→BDA-ring→unpause Space worked
  first try — prefer `bt.py keys` for dialog dismissal.
- Finance block `D55D` bytes (+5 `150`, +14 `146`) meaning; price/DF source-table identities.
- Rows 3–7 roles; `0x380A`-style gaps n/a here; economy tick location/timing (B10).
- Re-entry produced **zero** table diffs — under what condition does `0x2B` (or any refresh) run?
- **`fn0DAB_094B` credit *addition* anomaly (decoded shape 2026-12-11, role OPEN):**
  per-unit loop adds `max(2, Σ over counted units after the first of (RNG&0x0F)+3)`
  to `D370` (**`+=`, not a deduction** — Reko `fn0DAB_094B`). A fee would subtract;
  this reads like a payout/award path whose trigger condition is not yet mapped.
  Do not model as a fee.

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

Still open: any share price ≠ 1 (never observed — the "market" may be
flavor-only with flat pricing); allowance tick live fire (wealth never dropped
below 50 this session); −6/+6 (not observed; conservation held throughout).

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
- **Growth tick (GAME5 save, same day):** NasDiv D378 16451 → 18278 walking, untouched
  credits, finance byte +14 146→0 — exactly ×100/90 (NasDiv ticker divisor), i.e. the
  stock-growth branch fired at wealth 16508 >> threshold 50. This CONTRADICTS the
  "skip tickers iff threshold ≤ wealth" gating as the growth gate (loop.c carries a
  DO-NOT-FIX note; needs a Unicorn re-decode of 0800:029F..0448 with nonzero holdings).
  Also reframes GAME5: its 16451 NasDiv is a legit mid-game portfolio, not scratch
  clobbering (D374/D37C stayed 0/0 through two battles + walks).
  **RESOLVED 2026-12-15 — no contradiction:** the threshold is the full
  `D340:D33F` WORD and is save-dependent (50 at init, **3000 in the GAME5
  save**); 16508 ≥ 3000 puts GAME5 on the growth side exactly as observed, and
  the gates (`bD310 == 0`, machine-proven `JNE` skips) open in pre-entry
  load windows — i.e. the growth fired during load-sequence ticks, not on the
  map. loop.c note updated; NO Unicorn run needed (branches unambiguous in
  machine code — the ambiguity was Reko-level).
