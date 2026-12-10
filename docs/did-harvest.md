# DiD harvest — tools & method recovered for BattleTech

Source: the EF2000 private workspace at `../DiD` (`OpenEF2000` engine reimplementation
of a 1995 DOS flight sim). Surveyed 2026-12-10: `re/tools/README.md`,
`re/tools/README-debugger.md`, `re/notes/19-techniques.md`, `re/tools/emu_testbench.py`,
`emulator_hygiene.py`, `replay_claim_chain.py`, `rule_status.py`, `campaign-inspector/`,
`re/tools/ghidra/`, `third_party_tools/README.md`, both `AGENTS.md`.

## 0. Provenance & boundary

- DiD's `re/tools/*.py` are **their own code** (like ours); only the *method* is
  harvested here. No DiD game data, captures, disassembly, or decompiled output
  is copied — the same clean-room direction their `AGENTS.md` enforces toward
  `OpenEF2000` applies here toward `BattleTechCHI`.
- Anything below marked "BattleTech mapping" is a hypothesis until measured here.
- DiD target is a **32-bit DOS/4GW protected-mode** game; ours is **16-bit real
  mode**. Register/stack conventions in their scripts (32-bit `Emu.call`, `PT_LOAD`
  mapping) do NOT transfer literally — `tools/unicorn/rng_bench.py` is the
  real-mode adaptation, not a copy.

## 1. Method rules (adopted as policy)

From `DiD/re/notes/19-techniques.md` + `DiD/AGENTS.md`; all earned the hard way:

1. **Decode or measure; never fit.** A change that only moves a score is not a
   rule. Every claim needs a reference-side source: decompiled body, probe dump,
   or a replay that fails when the rule is wrong. Fitted values reproduce one
   capture and die on the next (their role-table/tanker-proxy incident).
2. **Cheapest evidence first** ("read the boarding list, not the flying plane"):
   file → archive entry → shipped table → decompiled loader → live probe, in
   that order. A live probe is the exception, reserved for values provably
   generated at runtime with no file/table origin. *We currently do this
   backwards* — emulator first. Flip it.
3. **Admissible evidence is build-bound.** An address/decompilation is evidence
   only for the build it came from. Our equivalents: UNBTECH.exe image bytes
   (static) vs live `0x3858/0x2A0F` session state — never mix without saying so.
4. **Freeze dead ends explicitly.** A session that moves nothing gets written
   down as frozen so it is never retried. Our WIP "parked/moot" lines are this;
   add the `frozen` state explicitly (see §4).
5. **Stop rule.** N failed attempts at one item → switch item. Prevents the
   four-reverted-attempts-at-the-wrong-layer cycle.
6. **Typing beats renaming; evidence rides the name.** Every Ghidra rename
   carries values/offsets/callers on the same CSV line; no evidence, no rename.
   A wrong name is worse than `FUN_`/`unknown`.
7. **Layer order.** Read the smallest function that decides the number, then the
   one that feeds it. When a rule "does not fire", measure its INPUTS before
   touching its logic.
8. **Curves, not dots.** Compare cumulative series (reference vs rebuild) to
   *localise*; decode functions to *explain*. Never tune constants to a curve.

## 2. Tool catalogue & BattleTech mapping

### 2.1 Unicorn testbench → ADOPTED (`tools/unicorn/rng_bench.py`)

DiD `emu_testbench.py` (232 lines): maps ELF `PT_LOAD`s at link addresses,
calls single functions with crafted records under Unicorn, sentinel `hlt` +
code-hook stop, `emu.call(func, eax=…, extra_stack=(…), limit=…)`, per-case
print tables. Used for element strength/liveness/veto/repair + RNG-draw-count
proofs.

Real-mode adaptation differences (16-bit has no flat 32-bit space):
- Function must live below 64K (`CS=0, IP=offset`); data stays at true runtime
  linear addresses via segment registers (our state at `ES:0x4FC0` → `0x3D540`).
- Link→runtime segment immediates patched in the emulated copy (+`0x17D` load
  bias — exactly what the DOS loader relocation does; asserted, not assumed).
- Stop on `retf` address via code hook (their sentinel-`hlt` idea, adapted —
  `retf` never executes, return frame is a tripwire).

**Measured 2026-12-10:** shipped `19FC:0BC0` bytes vs `CombatRng` port —
256/256 draws match from image default `04 03 02` AND live state `91 b8 9b`;
stream heads `04 8d 58 90 b0 28 f5 b8` / `b9 06 36 f0 af 78 62 0c`; BX/CX/DX/DI/SI
preserved; AH=0; fresh instances agree. First hard execution-proof that the port
matches the original bytes (T3 E1 was static+live-read; this is *execution*).

**Measured 2026-12-10 (v2 `die_bench.py`):** `017D:19F3` (die) + `017D:19DD`
(2D6) + `2FDC` (stack alloca) executed under Unicorn — 300/300 draws match the
port from both seeds, all faces 1-6, 2D6 range 2..12, FULL state parity
(including rejection re-roll advances). Calling-convention finds: 19DD
near-calls 19F3 whose far-`retf` consumes the near-IP + pushed-CS as its frame
(hand-rolled interop, traced end-to-end); `[bp-2]` local lives in 2FDC scratch
(needs the `mov ax,2` alloc); BX clobbered + CX/DX consumed as far-return
scratch BY DESIGN (assert SI/DI/SP only). Harness rules: CS never set by hand
(base quirk — entry copies below 64K, far targets at true linears); stop hook
must be per-entry top-level retf; `until=0`.

Next benches (same harness): weapon-record integration (09F1 SI derivation is
covered; the records themselves are runtime-built — needs a live snapshot).

**Measured 2026-12-10 (v3 `tables_bench.py`):** `1465` hitloc head (093F-098D)
+ kick slice (0990-09EE) + cluster slice (09F1-0A3C) executed under Unicorn —
H 48/48 (link 0x11-0x1B + FF-fallback, 2 BX), K 24/24 (slots 0/3/4/7, gate
2/2), C 20/20 (flags 1-8 + idx extremes), full RNG-state parity throughout
(the 2D6/0BC0 draws inside the readers advance exactly as the port predicts).
Tables THEMSELVES asserted vs docs: R0-R3 byte-exact, kick bytes
`[0x2E43]=0x13`/`[0x2E4B]=0x18`, cluster min-index byte, 93B length.
Mechanism finds: cluster base IS `0x2E5E` (indices 0-15 are hitloc R2-tail/R3
dead space — min live index 7*2+2=16); kick bytes overlap R0; `FE 05` pad at
`0x2E40-41` never addressed; `[0x3103]` is a BYTE store; SI is a C-slice
OUTPUT (`0x11`*weapon, assert it); caller frame (BP=SP) must be provided —
slices don't set BP. Harness rules added: one CS=0 page holds ALL procs at
true offsets (no collisions); per-slice top-level-retf stops; tables written
from image bytes once, runtime-built records crafted per run.

### 2.2 Live-session stack → TRAPS ADOPTED, fork ideas QUEUED

DiD's DOSBox-X fork carries three layers (TCP control channel, JSON-RPC agent,
curses debugger) plus two custom patches: a **value watch** (`DOSBOX_WATCHLO/HI`,
reports `WATCH/WATCHI/WATCHB` per distinct `CS:EIP`) and a **20 000-entry
traceback ring** written once on trigger (file ends at the event; tail = call
chain; `TAIL=300` ≈ 33 KB, no unbounded growth). This is their substitute for a
read breakpoint — directly relevant to our "who writes `[0x4FC0]`?" class of
questions, but it needs a forked DOSBox-X; Spice86 watchpoints cover the same
need today. QUEUED, not needed while `bt_*` watchpoints work.

**Traps that transfer immediately** (each cost them a session; several already
cost us one):
- `MEMDUMP` is **physical**; 32-bit guest data lives at **linear** addresses
  (their layout: code < 1 MB, data at `0x10000000+`). Our analogue: always
  convert with the pinned bias (`runtime_phys = link_phys + 0x17D0`) before
  trusting a dump — never trust a segment:offset at face value.
- **Never read an unmapped page** — it raises inside the CPU core and aborts
  the process (`E_Exit: PF Core without PF`). Our analogue: verify the mapping
  exists before `bt_read_memory` on exotic segments.
- **One MCP client at a time** (their accept loop serialises; second client
  looks like a dead server). Ours: kill stale sessions/ports before blaming
  the channel (`fuser -k 20000/tcp 8086/tcp` — already in AGENTS.md).
- **Polling "am I paused" without resuming returns the same stop forever**
  (23 identical reads). Always resume after a rejected stop.
- Filter watchpoint/breakpoint hits **on registers** (their `BPINT 21 40`
  fired on the wrong `AH=40` first — ours: the 0BC2 story-write proof filtered
  on CX/BX, same discipline).
- Screenshots, not sleeps, are the only reliable "is it ready" test; keys are
  mapper events with real names (`down`, not `ArrowDown`); timeouts lie about
  causes ("no such key binding" = emulation thread didn't answer).

### 2.3 Replay-as-differential → QUEUED (design ready)

`replay_claim_chain.py`: replays a decoded rule against **all 2 122 recorded
attempts**, expects all-but-last to fail and last to succeed; violations are
counter-examples worth reading. Cheapest falsification they have.

BattleTech mapping: our T3 comparator should grow from "one scripted battle"
to "replay every recorded round corpus" — capture inputs+outcomes once (RNG
pre-state, to-hit TN, hitloc row, cluster flag), replay the ported rule over
all of them. This replaces RNG-clocking AND single-battle anecdotes. Design
only; corpus capture is the prerequisite (E4/SRM2/E5 staging).

### 2.4 Curve comparison → QUEUED

`plot_curves.py`: cumulative reference-vs-generator series + difference curve;
a step = one package, direction of the error names the next decode. Rule:
fit curves to *localise*, decode to *explain*.

BattleTech mapping: per-round cumulative damage-per-location (reference live
log vs `CombatManager` simulation). Would have localised the halve-vs-full
damage question (07A8 vs 0BC2) without the four-trip watchpoint session.
Cheap and non-destructive — adopt when the round corpus (§2.3) exists.

### 2.5 Rule tracker → ADOPTED (format)

`rule_status.py` + `rules-status.csv`: states
`decoded / implemented / verified / open / frozen`, `--check` re-measures the
reference capture so `verified` cannot drift. Stop rule included.

BattleTech mapping: WIP.md stays the narrative ledger; ADD a machine-checkable
`docs/rules-status.csv` with the same five states for the combat rules
(RNG, heat, hitloc, cluster, to-hit, wrap-up, rout). `--check` = rerun
`tools/unicorn/rng_bench.py` + Runner vectors. (CSV not yet created — this doc
records the decision; creation is a 30-minute task.)

### 2.6 State-dump + diff + viewer → QUEUED

`campaign-inspector/`: JSON Schema for one campaign turn, `dump_diff.py`
(human + `--json`, exit 1 on real difference), standalone `viewer.html`
(no network, works from `file://`). Oracle extractor marks everything not
measured as `TODO(decode)`.

BattleTech mapping: a `combat-dump.schema.json` (units, armour/structure,
heat, RNG pre/post-state per round) + diff against `CombatManager` output
would make T3 a file comparison instead of a live session. Blocked on the
same round corpus as §2.3.

### 2.7 Ghidra pipeline + naming discipline → QUEUED

`EfRename/EfData/EfTypes/EfExport.java` driven by evidence CSVs; surgical
passes measured (rename ~8 s, export minutes); persistent project (never
`-deleteProject`); `watcomreg` cspec lesson (wrong cspec silently costs ~550
functions their args); `--frontier` queue (unnamed functions called by named
ones — grow the understood region at its edge).

BattleTech mapping: we have no Ghidra project for UNBTECH.exe; this is the
template if we start one (16-bit real mode, not Watcom). Not needed while
Reko + r2 + Spice86 answer questions. Revisit only for a routine where Reko
is ambiguous.

### 2.8 Hygiene script → ADOPTED (pattern)

`emulator_hygiene.py`: one command — kill (SIGKILL ×2, never `pkill -f`,
zombies reported not fought), harvest changed files to dated evidence dir,
restore install from backup, verify sha256. `--check` / `--keep` modes.

BattleTech mapping: our AGENTS.md already mandates truncate-`/tmp/emu.log`
and port-kills; ADD a `tools/playtest/emu_hygiene.sh` equivalent (kill + log
truncate + GAME5 hash verify). Creation queued with §2.5.

### 2.9 Misc transferables (already parallel)

- `spice86_mcp.py` (their minimal MCP client: handshake + call in one
  connection) ≈ our `tools/playtest/t3_trace.py`. Same lesson, both learned it.
- `dosbox_mcp_serve.py` (lazy stdio MCP bridge: start emulator on first tool
  call) — our `opencode.json` points at a *running* emulator; a lazy bridge
  would remove the boot-first ritual. Nice-to-have, low priority.
- `pack_corpus.py` + Savant (bulk-evidence) workflow is identical to ours
  (already in both AGENTS.md files). No action.
- `third_party_tools/` quarantine (Grumbel's ef2000-port, 597 recovered files,
  read-only hypothesis source, TACTCOM = aux build) mirrors our
  `reko/gencode` exclusion + "third-party patch claims are leads only" rule.
  Confirms the policy; no action.

## 3. Adoption ledger

| # | Item | State |
|---|---|---|
| 1 | Unicorn bench harness + RNG/die/2D6 proofs | DONE (`tools/unicorn/rng_bench.py` + `die_bench.py`, PASS 2026-12-10) |
| 2 | Method rules §1 as policy | DONE (this doc) |
| 3 | Physical-vs-linear + watchpoint-filter traps | DONE (this doc; AGENTS.md already covers ports/logs) |
| 4 | `docs/rules-status.csv` + `--check` | OPEN, ~30 min |
| 5 | `emu_hygiene.sh` (kill/harvest/verify) | OPEN, ~20 min |
| 6 | Round corpus capture (RNG pre-state + outcomes) | OPEN (needs E4/SRM2/E5 staging) |
| 7 | Corpus replay comparator (T3 Phase 2) | OPEN, blocked on 6 |
| 8 | Per-round cumulative damage curves | OPEN, blocked on 6 |
| 9 | Combat-dump schema + diff + viewer | OPEN, blocked on 6 |
| 10 | DOSBox-X value-watch/traceback fork | FROZEN (Spice86 watchpoints cover it) |
| 11 | Ghidra project for UNBTECH.exe | FROZEN (Reko+r2+Spice86 suffice; revisit on ambiguity) |
| 12 | Lazy MCP bridge | OPEN, low priority |
