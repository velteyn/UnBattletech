# Techniques — how this project extracts truth from a 1988 binary

Cross-cutting methods used across this repo. Tool references live elsewhere
([`tools/analysis-tools.md`](tools/analysis-tools.md),
[`tools/spice86-mcp.md`](tools/spice86-mcp.md)); game-specific playbooks live in
[`tools/staging-triggers.md`](tools/staging-triggers.md) and
[`t3-differential.md`](t3-differential.md). This file is the *how*: each entry
states the technique, when to reach for it, the concrete recipe, and a pitfall
learned the hard way.

Standing policies (adopted from [`did-harvest.md`](did-harvest.md)): **decode
or measure, never fit** · cheapest evidence first · frozen dead-ends (record
*why* a path failed, never re-try blindly) · stop rule (quit a line of attack
when its cost exceeds the value of the answer) · build-bound evidence (every
claim must terminate in bytes, traces, or green gates).

**Golden rule — fixture-first evidence:** run `python3 tools/verify_fixture.py`.
[`fixtures/unbtech_exe.json`](../fixtures/unbtech_exe.json) pins the exact
executable hash/size and byte-anchored function/data slices for the **locally unpacked working
copy `UNBTECH.exe`** derived from the shipped packed original `BTECH.EXE` (not an original
artifact; deterministic via `exepack.exe -d`); file offset +
bytes/hash is primary truth, runtime/Reko/`ghidra_guess_*` labels are derived
aliases. Docs/wiki/megamemory are caches, not evidence: a claim there is not
verified until re-anchored to the binary bytes or a witnessed trace/bench. If a
pattern is only plausible, tag it inferred/open; do not port it. The old
"terrain"/"fog-grid"/"viewport-struct" errors came from treating plausible
labels as facts; `40B4`, `32C6`/`2D1A` and the window/menu functions are now
byte-anchored in the manifest/fixtures or their owning docs.

## 1. Trust bytes, not labels

Reko pseudo-segment labels need a per-module file-seg correction (`-0x800`
for the `187F` module family); Reko_linear + `0x1D00` is NOT uniform. Ghidra
labels drift across analyses. The ground truth is always the byte string.

- Pinning: `runtime segment = link segment + 0x17D`; `file = link_phys +
  0x3400 = runtime_phys + 0x1C30`; DS data: `file = DS*16 + off + 0x1C30`
  (runtime DS) or `+0x3400` (link DS value). Anchors: RNG `19FC:0BC0` →
  file `0x1C7B0`; key-wait `173D:0259` → runtime `18BA:0259` → file
  `0x1AA29`; `06C3` file `0x1AE93` → live `0x19263`.
- Locate routines by signature, not arithmetic:
  `python3 -c "d=open('UNBTECH.exe','rb').read(); print(hex(d.find(bytes.fromhex('...'))))"`
  or r2 `/x`. When a label disagrees with a signature, the signature wins
  (caught a swapped-offset bug and an off-by-one entry this way).
- Triple-verify static claims before building on them: Reko ASM walk + r2
  `agf`/`pdc` + Ghidra `pdg`, byte-identical (done for the `06C3` dispatch).

## 2. Live traps with register context

The emulator's MCP breakpoints are the primary probe. Discipline matters more
than tooling.

- A breakpoint must sit on an instruction's **first byte** (off-by-one =
  silent miss). Verify entry bytes live (`read_disassembly`) *before*
  arming, especially after reboot (segments relocate deterministically, but
  verify anyway).
- A `MEMORY_WRITE` trip pauses the CPU *after* the write with latency — read
  registers **immediately**, before any resume/re-poll loop clears the state.
  The writer context (BX = target formula, CX = value written) is the whole
  point: 4 trips at `1465:0BC2` proved `BX = 0x7D*slot+hitloc`,
  `CX = record-byte0 damage`.
- `CPU_EXECUTION_ADDRESS` bps mark routine entry/ret for arg capture
  (`read_stack` gives the pushed args) and completion dumps (buffer in/out).
- Pause/resume races are the main failure mode: never auto-resume inside a
  poll loop; poll state first, act second. The emulator also pauses on key
  injection, which looks identical to a trip — disambiguate via CS:IP.

## 3. Probe-log + snapshot + screenshot triangulation

No single source attributes a combat event. Three together do: the `03F5`
text-probe log (who fired what, Hit/Miss, location text), `bt_read_registers`
at the trip (exact value written, target formula), and `t3_trace.py`
snap/diff (pre/post armor, max, aux, RNG). Screenshot per round for the
message text the log window may have truncated.

- Canonical example: an SRM2 round reconstructed as ML(5, rec `0x10`) +
  SRM2(1×2, rec `0x1D`) = 7, no halve, from probe texts + WP trip (bp11,
  `CX=2`) + snap deltas (loc6 −7) + draw-stream simulation.
- Always snapshot RNG with state (`0x3858:0x4FC0`): pre/post pairs turn a
  round into a replayable record (`srm_r3 rng 10 32 9e → srm_r4 7e 47 30`).
- Screenshots need zoom-crop reading for menus (see §4); full frames for
  battlefield state. Screenshots are evidence of *display*, never of memory.

## 4. Input control without a debugger

GDB watchpoints emit host addresses (useless); the MCP key tools have
quirks. The reliable stack:

- **BDA ring-buffer injection** (proven): HTTP PUT `(ASCII, scan)` at the
  `0x041E` tail, advance tail mod 32, unpause. Exactly one menu step per
  injection. `bt_press_key` **double-steps** battle menus (even-indexed
  items unreachable) — never use it for menus.
- **Zoom-verify before every ENTER**: crop the menu region, magnify 6×,
  confirm the highlight, then commit. Blind sequences drift (message
  dismissal eats keys; menus wrap; highlight position carries over).
- Know the menu units: encounter `Yes/No` = evade roll (fail → forced
  battle); in-battle Flee = party-wide elude roll (~half); `Computer`
  battle order **stalls the AI** (override with manual orders); REX-style
  RUN prompts delete orders on either answer — dismiss with SPACE into
  cursor mode instead.
- **Scripted replay** (the authors' own testbench): `[0x3938]=1` +
  `[0x39F8]=cursor` + keys at `0x2A0F:0x27B0`; pad with `0x48` delays; never
  press real keys mid-script. Proven live (25 script bytes consumed).

## 5. State surgery (and its limits)

HTTP PUT `/api/memory/{phys}/byte` (`{"value": N}`) sets any story/flag/RNG
byte; host PUTs don't trip emulator watchpoints, so **always read back**.

- Pre-battle buffing works (combat copies state at battle start); mid-battle
  writes are ignored (verified: ignored, not applied). Re-buff per battle.
- **Implant staging** (deterministic battles): copy the 125 B template
  (e.g. WASP at seg `0x2965:0x036D`) into enemy story slots **at the
  encounter dialog**, verify at the battle menu (RNG untouched). Hard rule:
  implants only take where the dialog already fields that slot class — a
  WASP written into a humans-only battle is a **ghost** (never acts, never
  targetable; the roster follows the dialog, the combat copy is made at
  battle start). Slot byte0 `0xFF` = EMPTY regardless of stale name tails.
- **Leave-no-trace corruption tests**: write a marker (e.g. 64× `0x0C`),
  hold the mode, screenshot-diff (~469 map twinkles vs 0 border changes
  decides EGA-visibility), then restore bytes and re-verify.

## 6. Determinism harness

The original's RNG is a pure draw-count function (state = 3 bytes at
`0x3858:0x4FC0`, image default `04 03 02`; the attract-demo path is the only
writer). Consequences, all used:

- `replica_next/die/2d6` in Python mirror the shipped bytes exactly; simulate
  forward from any snapshot to test hypotheses (draw-count alignment,
  cluster-table index resolution).
- A pre/post RNG pair pins a round's full draw stream; partitioning it by the
  static draw census turns observations into per-shot dice.
- Unicorn benches execute shipped slices (`rng/die/tables_bench.py`, venv
  `venv-bt`): 256/256 draws, 48/48 hitloc, 20/20 cluster.
- Reference outputs are pinned by hash, not by recollection: FNV gates for
  RLE (`MAP.ICN 0x7ac22cac`, BTBORDER col-major `0xb255aaa9`, BTTITLE
  `0x0ab25950`), 68-record corpus grounded to the EXE sha256, captured
  vectors in-repo (`docs/engine/0163-vectors/`).

## 7. Differential method (DiD)

`replay_corpus.py build` (original-bytes Unicorn sweeps → `corpus/shots-v1.json`)
vs `check` (mirror-only, `agree N/M`, exit 1). `combat_diff.py` does the same
through the C binary via a flat-argv `--shot` interface (no JSON parser in C).

- `check_shot` verifies **whatever is present** (hitloc range, `hits*dmg ==
  total`, tn consistency) — records carry their uncertainty in `note`
  fields; draw-exactness applies once scripted runs pin the full order.
- Divergences triage as **D1** (draw-count/order), **D2** (value/table), **D3**
  (outcome with draws aligned). D-class items are surfaced, never fitted:
  the table-vs-note dispute and the halve removal both came out of this.
- **Negative control is mandatory**: corrupted corpus must FAIL
  (`agree 70/72`, exit 1). A gate that can't fail proves nothing.

## 8. Anti-tautology

Every executable claim needs a control that would catch vacuity:

- Perturbation asserts in selftests (flip a table byte, swap two tables,
  alter TN input → output must change; reverted after).
- Corrupted-corpus runs for every comparator.
- Phantom-hunt: messaged "hits" with zero armor delta anywhere are D3
  candidates, not damage — snap-diff before concluding.
- Cross-verify independent implementations against each other (C binary vs
  Python mirror vs Unicorn bytes gave `40/[129,12,9]` three ways).

## 9. Evidence & continuity discipline

- `docs/WIP.md` is a living ledger: one entry per session, newest first,
  open items with owners. `docs:` commits separate doc fixes from code.
- **Documentation Priority Rule**: contradictory discovery → grep ALL `.md`
  for the wrong claim, fix every occurrence first, then code. Never build on
  a known-wrong doc.
- The project knowledge graph (`understand → work → record`) is session
  memory: query before tasks, record specifics after (param names, defaults,
  file+line, rationale). Concepts over claims; update, don't duplicate.
- Wiki pages human-read get synced on findings (`gh` + wiki remote); graph
  and docs carry the machine-readable continuity.

## 10. Subagent operations

Two agents, two contracts (fresh sessions only — completed ones can't resume):

- **bulk-evidence** (read-only): pack the corpus (`pack_corpus.py`, parts +
  manifest), ask narrow gradable questions, demand a citation per claim.
  Verify **every** returned fact against source yourself (known failure
  mode: segment conflation; ~92% recall). Record survivors in the graph
  yourself — it has no write access.
- **builder** (general): brief with spec + provenance + gates + explicit
  open items; forbid fitting ("surface D-class items, don't resolve them").
  Verify before accepting: clean `-Wall -Wextra` rebuild, green selftest,
  independent spot-checks (hand-computed or cross-implementation), an
  independent perturbation, and a diff read for scope creep. Record the
  session ID for follow-ups.

**Go-roster model pipeline (2026-12-25; we have an OpenCode Go paid
subscription, so all agent defaults are chosen from the Go roster; free
`opencode/*` promos are not used by project agents):**
- `bulk-evidence` default `opencode-go/subq-savant-1.5` (4M context, 1M
  output; Go roster). Pack parts with `pack_corpus.py ... --max-bytes 8000000`
  (~2M tokens per part); the tool warns if a single oversized file exceeds the
  cap. Go monthly allowance: Savant has a $30 monthly-usage limit on Go; all
  Go models share one allowance. If Savant quota/region limits require a 1M
  fallback, override the same agent to `opencode-go/deepseek-v4.1-flash`
  ($100 monthly limit), `opencode-go/muse-ember-1.1` ($60), or
  `opencode-go/hy4-flash` ($100), and cap parts at `--max-bytes 2000000`.
- `general`/`explore`/`helper-local` default `opencode-go/deepseek-v4.1-flash`
  (1M context, strong agentic coding; $0.15/M in, $0.60/M out, $100 monthly
  limit on Go; same model as the primary session). Free promos rotate and hit
  daily request limits (flint-v1.1-free hit its limit after one builder run),
  so they are not defaults. Avoid contributor/training Go free models
  (`beam-contributor`, `iceman-contributor-free`) for sensitive notes.
- Verification rule unchanged: every cited fact is re-checked against source
  because the corpus can itself contain contradictory old claims. A 2026-12-25
  A/B on a 1.9 MB pack: `muse-ember-1.1-free` returned all graded facts and
  flagged the `4DC7`/`2DA8` doc-vs-Reko contradiction; `nemotron-3.5-super-vl-free`
  missed that contradiction and repeated the stale doc claim. Free
  `flint-v1.1-free` then implemented the M3.3c fix/commit (`23dd7e4`, 64 OK)
  before hitting its free usage limit; primary verification validated all gates.
