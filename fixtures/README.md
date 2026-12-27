# Frozen fixtures — the golden rule

> **Golden rule (binding):** the packed executable bytes and witnessed runtime
> artifacts are the only ground truth. Documents, wiki pages and megamemory are
> caches of interpretations, never evidence. Every behavioural claim must cite a
> byte anchor (file offset + hash), a witnessed runtime fixture, or a green
> bench/replay artifact. Anything else is explicitly inferred/open. **Never fit;
> decode or measure.**

## Run the gate

```bash
python3 tools/verify_fixture.py
# or if the gitignored EXE lives elsewhere:
python3 tools/verify_fixture.py --exe /path/to/UNBTECH.exe   # locally unpacked working copy (see below)
```

The script verifies:
- the exact executable size and SHA-256;
- every function prologue anchor slice (bytes + SHA-256);
- every DS-relative data-table fixture at `file = 0x3A1B0 + DS_offset` (bytes +
  SHA-256), for runtime `DS=0x3858`;
- the tracked 209-record combat corpus (`tools/playtest/corpus/shots-v1.json`)
  hash + record count;
- optional local live artifacts (live window descriptor table, mode-13h
  palette/screenshot) when present; missing optional artifacts print `SKIP`, not
  failure.

Binary is **gitignored** under `original/`; the manifest pins the identity of the
**locally unpacked working copy** `original/exe/UNBTECH.exe` (size `260528`, SHA-256
`e29007761fadd8679521d1fb1dc6b488f87c718ed8a4636cb4ffbe4bc4ed5306`). It is **not an
original shipped artifact**: the project author created it with `exepack.exe -d` from the
shipped EXEPACK-packed original `BTECH.EXE` (152429 B, SHA-256
`15a1712682cf1fe50ca9e6a68a4b31d3bef7912401915edf7bb6242be193562a`) for manual analysis
(Ghidra/r2/Reko) because the packed version gave strange tool results at the time. The
unpack is deterministic and reproduces the working copy byte-for-byte. All fixture file
offsets/Reko labels refer to this unpacked working copy unless noted. **Known crack note:**
the project's packaged `BTECH.EXE` (sha256 `15a17126…`) and its unpacked copy (`UNBTECH.exe`,
`e2900776…`) carry the one-byte training-quiz-bypass patch at packed `0xD2DE` / unpacked
`0x104DE` (`0xEB` vs pristine `0x74`); pristine 1988 floppy original `BTECH.EXE` is sha256
`615c7535dee64038c50aaa21a32012811e134bf0d743adf61ecd6b9d55034103` (unpacked sha256
`54448408…`), verified via Archive.org item
`battletech-the-crescent-hawks-inception-1988-infocom-ms-dos` (`$VERIFY.EXE` prints `GOOD`).
No fixture anchor covers `0x104DE`.

## Files

| File | Purpose |
|---|---|
| `fixtures/unbtech_exe.json` | Schema-1 manifest: binary hash, address anchor slices, data-table fixtures, golden runtime fixture metadata |
| `tools/verify_fixture.py` | The gate (stdlib only) |

## Rules for adding a fixture

1. **File offset is primary truth.** Record `file_offset`, `length`, exact
   `bytes_hex` and `sha256`. Runtime/Reko/`ghidra_guess_*` labels are aliases in
   `aliases`, never the identifier.
2. **Address mappings are derived, not copied.** The known mapping pitfalls:
   - runtime segment = link segment + `0x17D`;
   - `file = link_phys + 0x3400 = runtime_phys + 0x1C30` for the standard case,
     but per-module variance exists (`00D5`: observed live `0x18C75`, formula
     predicts `0x18C81`);
   - Reko pseudo-segment labels have per-module correction (`-0x800` family);
     `Reko_linear + 0x1D00` is not uniform;
   - DS-relative runtime data for `DS=0x3858`: `file = DS*16 + off + 0x1C30 =
     0x3A1B0 + off` (verified for the table fixtures here).
   Always locate routines by prologue **byte signature** and record the observed
   bytes; never trust label arithmetic alone.
3. **Data semantics need writer/reader proof.** A table fixture pins bytes; its
   `description` must only state meanings verified by all writer/reader sites
   and, where relevant, live state. Otherwise mark it inferred/open in docs.
4. **Runtime fixtures are referenced, not fabricated.** Put local evidence under
   `/mnt/data/opencode/...` (or another local path), record `local_path`,
   `required: false`, size/SHA-256 and what it witnesses. Tracked required
   fixtures (like the replay corpus) use `required: true`.
5. **Changing a fixture is a truth event.** Re-run
   `python3 tools/verify_fixture.py`, update canonical docs, wiki and megamemory
   in the same turn (Documentation Priority Rule in `AGENTS.md`).

## Golden temporal runtime fixtures (local evidence)

| Fixture | Witness |
|---|---|
| `tools/playtest/corpus/shots-v1.json` (tracked, required) | 209-record combat replay corpus; `combat_diff.py` 209/209; sha `e76efffb…` immutable |
| `tools/playtest/corpus/shots-v1.normalize.json` (tracked, required) | metadata overlay for 13 live-shot records (canonical SRM2 idx 29, interval-only totals, dr2b/Qless provenance); pins corpus sha; `live_shots_diff.py`/`verify_fixture.py` |
| `/mnt/data/opencode/ui-window/live_descriptors.bin` (optional) | live `1E56` window/menu descriptor table, ids 0–8 + menu1 |
| `/mnt/data/opencode/viewport-live/mode13_palette.json` (optional) | mode-13h DAC palette proof, 64000/64000 recombination |
| `/mnt/data/opencode/viewport-live/mode13_shot2.png` (optional) | live mode-13h world-map screenshot reference |
| `fixtures/runtime/ai_round_game5_v1.json` (tracked, required) | live GAME5 battle: 03AB plan + round 1/2 pre/post tables, unit coords, RNG, breakpoint trace |
| `/mnt/data/opencode/viewport-live/map_plane0..3.bin` + `map_mcp.png` (optional) | Live fresh new-game frame; 11:55 planes raw `FA1BAA06`/map `3622A872`/left `A50BCF3D` match C 4-frame render 64000/64000; after the resident 2FE8:0 fold they match `map_mcp.png` 64000/64000 |
| `fixtures/runtime/fresh_map1_frame_v1.json` (tracked, required) | Fresh start state/palette/pins/live hash manifest (party descriptor 0xA6 8×8, block codes `93 94 95 9B 9C 9D A3 A4 A5`, pins `DE4150AE/89554320/96CB3402/7DF2D70B`, mapped `3C775705/20C3C435`, HUD `CC4C1847`); `selftest_fresh_start` group 70 |
| `fixtures/runtime/ai_round_game5_v2.json` (tracked, required) | live GAME5 4-humans battle: base/plan/round state, map props + 1DF8 [09ED] base trace (`1C49`), round LoS bases, RNG 690d0b->788596; gate `tools/playtest/ai_diff.py` (full 1DE9 segment; 1314/13D9 map window; plan paths 576/576 + round facing/396C + negative control; 0 known-open notes) |
| `fixtures/runtime/world_visual_parity_v1.json` (tracked, required) | Emulated Spice86 EGA 4-plane-index frames vs C fresh/right/right+pgdn across three 240B phases: all 9 full 320x200 frames byte-identical 64000/64000 (FNV `FA1BAA06/A10B8F3E/628AA36B`, `FAA3BBCB/B1849540/58D7BA32`, `0888B2C1/B604A143/14BDD7B0`); group 72 `selftest_world_visual_parity`; local copies/side-by-side PNGs `/mnt/data/opencode/world-visual-verify/` |
| `fixtures/runtime/citadel_scene_visual_v1.json` (tracked, required) | Live Spice86 EGA 4-plane-index frames for Citadel entry (`DS:0x141A[1]=17` → O17.ANM frame 0 at window4 (8,8) over retained world panel + BLD window6; full frame FNV `F7B1CBB7`) and Request to see Katrina (menu 8 selection 0 → FB wait-key; FNV `93D5B540`); O17 crop FNV `AF24C68A`; C group 73 `selftest_citadel_scene` matches both 320x200 frames byte-identical 64000/64000; local frames `/mnt/data/opencode/citadel-visual-verify/` |
| `fixtures/runtime/title_music_timing_v1.json` (tracked, required) | Static decode of `WWOODBT.SIF`/`204B` PC timing: `204B:0048` PIT ch0 divisor `0x0FFF` (291.375 Hz, 3432 µs/tick); `204B:0298` advances one SIF byte per 4 ticks = `13.728 ms`/event (72.845 events/s; 4352 bytes = `59.744 s`, correcting old 219.7 ms/956 s model); note/rest divisor + stream end decode; C group 44 checks tone `hz=1319`, `us=13728`, 4187/4188-retrace end boundary |
| `fixtures/runtime/world_anim_timing_v1.json` (tracked, required) | Live Spice86 fresh-MAP1 `w5800` timing capture (26 transitions / 5 s, mean `0.1938 s`, min `0.1806`, max `0.2068`, polling upper-bound) plus static `0800:0000` idle-counter decode: initial `[bp-0x1A]=0`, reload `0x0A` at `l0800_044A`, no-key `1F3D:0006(1)` one vertical retrace + `DEC`/`JNS` skip → 11 vertical retraces per map animation/render spin (~157 ms min at 70.086 Hz), key immediate; C group 75 `selftest_world_timing` mirrors it |
| `fixtures/runtime/citadel_talk_visual_v1.json` (tracked, required) | Live Spice86 EGA 4-plane-index frames for Citadel “Talk to others”: Nobody + FB wait (FNV `AAAB7A7E`, md5 `396769e5…`), after-key main menu row3 (`AB41F65B`), NPC list menu 0x14 with slot1 `b8=0x12`/`b9=5` (`4DB27C0B`), selected NPC row0 dialogue + FB wait (`A02EA051`); C group 74 `selftest_citadel_talk` matches all four full 320x200 frames byte-identical 64000/64000 and covers real 24C2→1631:0006 walk/arrival (`0C45/C014` → `0C66/C014`, arrival `b8=0x27`, `b9=0x17`, dest `0C11/C059`); local frames `/mnt/data/opencode/talk-visual-verify/` |
| `fixtures/runtime/world_npc_visible_v1.json` (tracked, required) | NPC visibility evidence: `0800:0848` relX lower bound is sign-extended imm8 `0x8D` = **-0x73** (not `+0x8D`); `409A[16..23]` aliases `40AA`/`40A6[4..11]` = `0x10` -> descriptor `0x10E`; live Spice86 forced-state render at `(104,96)` matched the 8x8 `0x10E` pattern; live settled 24C2 walk state matched C (`slot4 b8=0x12,b9=0, 4004[20]=0C5F/C017, 409A[20]=0x14 -> descriptor 0x112`); C steps 4..49 draw the walking NPC, step 88 matches live; groups 70/72/49 (+60 v60 mirror correction) |

New golden runtime captures should be listed here and in the manifest, with the
exact save/boot state, input sequence and observed address values in
`docs/WIP.md` or the owning canonical doc. Capture detail for `ai_round_game5_v1`
(manual-mode GAME5, RNG seed 04 03 02, live 1631/1AE8/183B code addresses by
signature search) is in `docs/combat-system.md` §3.10.
