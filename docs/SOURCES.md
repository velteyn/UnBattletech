# Sources & Evidence Policy

> How the RE record is built, and how to turn "something we read/remember" into a **verified** fact.
> Read alongside `README.md` §1 (the two deliverables) and §5 (retro archaeology).

The recreation **poses on the reverse engineering** (`README.md` §1). The RE in turn draws on several
kinds of source with different reliability. This file says what each source is authoritative for, and
the workflow that promotes a claim to "verified".

---

## 0. Fixture-first golden rule (binding)

The only ground truth is the executable bytes and witnessed runtime artifacts:

- **Fixture manifest:** [`fixtures/unbtech_exe.json`](../fixtures/unbtech_exe.json) pins
  `UNBTECH.exe` (size `260528`, SHA-256
  `e29007761fadd8679521d1fb1dc6b488f87c718ed8a4636cb4ffbe4bc4ed5306`), which is a **locally
  created unpacked working copy** derived from the project's packaged `BTECH.EXE` with
  `exepack.exe -d` — **not an original shipped artifact** — and carries byte-anchored
  prologue slices, DS data-table byte fixtures (base `0x3A1B0` for runtime `DS=0x3858`), and
  golden runtime fixture metadata. Run `python3 tools/verify_fixture.py` (see
  [`fixtures/README.md`](../fixtures/README.md)).
- **File offset is primary truth.** Runtime segment:offset, Reko pseudo-segment labels and
  `ghidra_guess_*`/`unknown_*` names are derived aliases. Locate routines by byte signature;
  per-module variance exists, so never trust label arithmetic alone.
- **Cite evidence or mark open.** A verified claim cites a fixture ID / byte offset+hash / live
  trace / bench / green diff. An interpretation that has not been witnessed is 🟡 inferred or ❓
  open and must not be implemented on.
- **Never fit; decode or measure.** Docs/wiki/megamemory are caches of prior interpretations,
  not evidence. Re-verify against the binary/trace before promoting any claim or porting it.
- **Known one-byte crack in the packaged/working copy:** our `BTECH.EXE` (152429 B, SHA-256
  `15a1712682cf1fe50ca9e6a68a4b31d3bef7912401915edf7bb6242be193562a`) has `0xEB` at packed
  offset `0xD2DE` (unpacked `0x104DE`) where the pristine 1988 floppy original has `0x74`
  (training-quiz bypass; see `docs/combat-system.md` §25.6.12). Pristine original packed
  `BTECH.EXE`: 152429 B, SHA-256
  `615c7535dee64038c50aaa21a32012811e134bf0d743adf61ecd6b9d55034103` (Archive.org item
  `battletech-the-crescent-hawks-inception-1988-infocom-ms-dos`, zip md5
  `d1b7d0a56276c5a3406cc25c8303d6c3`); its `exepack.exe -d` output is 260528 B, SHA-256
  `544484085eb73bd8a1554c45ab0490014c6c0727ecd6221feffc6884528853e4`. All fixture anchors
  and tables are unaffected (none covers 0x104DE). A pristine local copy is retained outside
  git at `/mnt/data/originals/BattleTech-1988-MS-DOS-IA/` (original zip, `extracted/` 79 files,
  `unpacked/BTECH_clean_unpacked.exe`, `verify_disk_qa_report.txt`, `diff_vs_project.txt`,
  `SHA256SUMS`, `README.md`).

A changed byte anchor/table requires updating the fixture manifest and running the gate in the
same turn as the docs/wiki/memory sync.

---

## 1. Source classes

| Class | On hand today | Authoritative for | **Not** authoritative for |
|---|---|---|---|
| **The executable** | shipped original `BTECH.EXE` (EXEPACK-packed) and its deterministically unpacked working copy `UNBTECH.exe` (unpacked locally by the project author for manual analysis because the packed original gave strange tool results; frozen in `fixtures/unbtech_exe.json`, not an original artifact), `reko/` | actual behaviour — **ground truth**; when a source disagrees with the binary, **the binary wins** | design intent |
| **Runtime traces** | Spice86 emulator + 23 `bt_*` MCP tools; `tools/playtest/bt.py`; the `GAME1–6` save pack | exact runtime values / behaviour | intent, unseen code paths |
| **Original documents** | *original manual, clue/hint book — **to acquire*** | **design intent**, rules, terminology | exact runtime behaviour / numbers |
| **Published walkthroughs** | `docs/walkthrough/bt-walkthrough-1..3.md` | navigation, sequence of events, hints | exact numbers, code semantics |
| **Personal playtesting** | the author's sessions (logged in `UNVERIFIED_DISCOVERIES.md`, `AGENTS.md`) | what a player observes; **hypothesis generation** | things not yet reached; internal values |
| **Sibling games** | *Mines of Titan* (fingerprinted, `docs/engine/fingerprint-mines-of-titan.md`); later Westwood engines | shared **engine** structure/idioms | game-specific logic |
| **Decompiler output** | `reko/UNBTECH.exe.c` (+ `reko/segments/`) | control flow, data layout | optimised/ambiguous semantics; some segments absent (`19EF`, `1000`) |

Order of precedence for a *behavioural* claim: **executable / runtime trace > personal playtest
observation > original documents (intent) > walkthrough > inference**. For a *design-intent* claim the
original documents rank highest.

---

## 2. Evidence tags

Every factual claim in `docs/` gets one of:

- **✅ verified** — reproduced against the binary/emulator; cite the fixture artifact (file
  offset+hash, trace, screenshot, byte-compare, bench/diff) + date. If it is in the manifest,
  cite the fixture ID.
- **🟡 inferred** — consistent with evidence but not directly reproduced; state the basis.
- **❓ open** — known unknown; list what would settle it.

A claim with no tag is treated as **❓ open**.

---

## 3. Workflow: source → verified fact

1. **Capture the claim** from a source (manual line, walkthrough step, or a personal playtest
   observation). Write it as a testable hypothesis.
2. **Reproduce it** in the emulator: drive the original with `tools/playtest/bt.py`, capture the
   trace/screenshot/memory values via the `bt_*` tools.
3. **Decide**: if the source and the binary disagree, **record the binary's behaviour and mark the
   source claim as superseded** (e.g. the `NEW_GAME_INIT = 1500 cr` correction).
4. **Document** with the evidence tag + pointer; update every doc that repeats the old claim
   (Documentation Priority Rule, `AGENTS.md`).
5. **Only then** feed it into the recreation — or mark the recreation's behaviour as a **guess**.

---

## 4. Sources on hand vs to acquire

**On hand:** shipped packed `BTECH.EXE` + locally unpacked analysis copy `UNBTECH.exe` (derived, not original); full Reko decompilation; the 3 walkthroughs; the extracted story
text (`docs/story/STORY_TEXT.txt`); the 6-slot save pack; Mines of Titan for engine fingerprinting.

**To acquire (retro archaeology):**
- Original **manual** and the **clue/hint book** (Infocom).
- 1988–89 **magazine reviews** (design intent, screenshots showing intended UI).
- **Other-platform ports / "Gold" editions** (different compilers expose different structure).
- Additional **Westwood** titles for the viewport/engine model (Eye of the Beholder, Kyrandia,
  Lands of Lore).

Acquired material must be stored outside `original/` as **notes/citations** (not copyrighted text in
the repo), with each extracted fact re-verified per §3.

---

## 5. Playtest observation log

Personal experience is a first-class evidence source here. Each observation should record **date +
what was done + what was observed live**, and live in:

- `docs/UNVERIFIED_DISCOVERIES.md` — running log of observations and open questions.
- `docs/engine/*.md` — once a runtime mechanic is reproduced (input/navigation, combat flow, viewport).
- `AGENTS.md` — ops-facing gotchas and corrections.

Examples already promoted this way: arrow-key movement; tile-triggered building entry + walk-down
quirk; ComStar location/flow; cadet allowance behaviour; the `NEW_GAME_INIT` credits correction.
