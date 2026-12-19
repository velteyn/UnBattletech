# Secrets, easter eggs & the authors' own bench

> **Canonical owner:** this chapter owns the inventory of in-game secrets, jokes and
> author/dev artifacts. The operational staging APIs and exploit details stay in
> [`tools/staging-triggers.md`](tools/staging-triggers.md); the full run record and
> reverse-engineering of `$VERIFY.EXE` is in §2 below.
>
> Evidence rule: every claim below is either byte-verified (file offset / decrypted BLD
> payload / observed emulator output) or marked 🟡 inferred / ❓ open. No fitting.

## 1. In-game secrets and hidden content

### 1.1 Secret Phoenix Hawk LAM
The big hidden reward: in `ENDMECH.BLD` (the corridor with the Y21 machine), moving south
along the western corridor and through the apparently blocked corridor reveals **your
father's hidden Phoenix Hawk LAM**. Story summary: [`story/story-arc.md`](story/story-arc.md)
(§ cache/Phoenix Hawk LAM), walkthrough: [`walkthrough/bt-walkthrough-1.md`](walkthrough/bt-walkthrough-1.md).

### 1.2 Hidden Star League cache
The end-game cache is a multi-flag secret spanning several BLDs:
- `HUT.BLD` repairs the holodisk and sets the password flag `D30C[0x36]`;
- `FROB.BLD` owns the quiz flags `D30C[0x30]`/`[0x31]`, and `VIEWDISK.BLD` contributes
  `D30C[0x32]` (`F4 32 01`);
- `ENTRANCE.BLD` tests `F7 36` + the code-key flags; `FINDIT.BLD` locates the cache.
- **Orphan flag:** `D30C[0x35]` is set alongside `0x36` in `HUT.BLD` but has **no
  `F7 35` consumer in any BLD** (purpose open; [`story/story-system.md`](story/story-system.md) §Cache entry).

### 1.3 Double agents
Several recruitable Crescent Hawks are secretly Kuritan double agents; `PARTY.BLD` has the
betrayal branch (["story/story-system.md"], `original/bld/PARTY.BLD`). The "holocard"
recruitment sequence (`HOSPITAL.BLD`, etc.) is the cover story.

### 1.4 Names, in-jokes and gag text
- **Dr. Edward Tellhim** — the reclusive scientist is a pun on "tell him" (`CITADEL.BLD`
  exhibit text, `HUT.BLD`); he built the cache lock and complains that Jeremiah Youngblood
  still owes him C-bills and **Xantaran ribeye steaks** (`HUT.BLD`, decrypted text ~offset
  6250 in payload).
- **Frob's Electronics** (`FROB.BLD`): a shop named "Frob" whose salesman is literally
  "ROB[be]d" of his commission:
  > "…all the effort expended, and you ROB him of his commission." (`FROB.BLD`, payload
  > offset ~1548)
- **Rusty knives** (`WEAPON.BLD`, payload offset ~1158): "Rusty knives do more damage than
  clean ones, because of the **tetanus value**… almost free, though, at only 2 C-bills
  each."
- **The mayor's mop** (`MAYOR.BLD`, payload offsets ~4595/5112): the kitchen chase ends
  with "a vivid description of the mop in unflattering terms" after the mayonnaise slip.
- **Training insults** (`TRAINING.BLD`, payload offset ~3736): a bad loss earns "you're
  likely to be the **butt of the jokes** for a while."
- **`boogie.`** — a stray one-word dialogue option sits in the unpacked working copy `UNBTECH.exe`'s text pool at
  **file `0x3E67F`**, alongside street-NPC replies ("Go away, kid, you bother me.", "Kids
  these days…").
- **Shop robbery / impound memory**: `WEAPON2.BLD` is a scripted robbery scene; `GARAGE.BLD`
  remembers if you stole a 'Mech earlier and refuses reentry ("rampage of slaughter and
  destruction").
- An EXE dialogue string advertises "damaged. We have a special on heat sinks this month:
  only 800 C-bills each!" (flavour text in the unpacked working copy `UNBTECH.exe`, not a shop mechanic).

### 1.5 Shipped-but-unused assets
`$VERIFY.EXE` names files the game itself never loads:
- **`O17–O21.ANM`** (and `O16.ANM`) are shipped animations beyond the 22-clip `O0–O21`
  range used by the game logic;
- **`STARLEAG.ICN`** is never loaded by the game.
All are present on disk and verified by `$VERIFY.EXE` (see §2).

## 2. `$VERIFY.EXE` — the shipped disk-integrity QA tool

**Artifact:** `/home/velteyn/projects/Reversing/BATTLETECH_CHI/$VERIFY.EXE` (not tracked in
`original/other/`); 16,281 bytes, MS-DOS MZ, Microsoft C 5.0, dated 1988-10-25;
SHA-256 `b410e7135dc48523452dfd14f2288a1374f9d26f6774337a554190811e1a856d`. The game never
references it.

### 2.1 Static specification (byte-verified)
The checker is a single main loop (`file 0x400` load base; DS base = file `0x2f20`, link
paragraph `0x2b2`):
- **Name table:** 79 NUL-terminated strings at DS:`0x42` (file `0x2f62`), pointed to by a
  far-pointer table at file `0x32e6` (DS:`0x3c6`).
- **Two disk passes** with lengths from file `0x347e` (`2c 00 2f 00` = 44 and 47):
  - pass 1 list at DS:`0x502` (file `0x3422`, 44 bytes);
  - pass 2 list at DS:`0x52e` (file `0x344e`, 47 bytes).
  - Total **91 entries over 78 distinct filenames** (13 names appear twice: 12 shared
    between the passes — `O0.ANM`, `MAP10.MTP`, `MAP12.MTP`, `MAP13.MTP`, `BTSTATS.CMP`,
    `GARAGE.BLD`, `COMSTAR.BLD`, `ARMOR.BLD`, `WEAPON.BLD`, `BARRACKS.BLD`, `REPAIR.BLD`,
    `LOUNGE.BLD` — plus `INFOCOM.CMP` listed **twice within disk 2**).
- **Disk prompt:** each pass probes a sentinel file (`BTECH.EXE` for disk 1, file string
  DS:`0x35b`; `INFOCOM.CMP` for disk 2, DS:`0x365`). On open failure it prints
  `Please insert the BattleTech [Game Disk | Disk 2] in the drive.`
  (strings at file `0x3291` / `0x32af` / `0x32b9` / `0x32c0`), waits for a keypress, and
  retries the pass.
- **Per listed file:** opens it, reads it one byte at a time, and adds every byte
  (unsigned) into one shared 32-bit accumulator (starting at 0, never reset per file);
  closes it. A file failure marks the run bad.
- **Progress:** prints `%d%%\n` (`%d%%` at file `0x32d0`) after each entry — **no
  filename, no per-file verdict**.
- **Final verdict:** compares the 32-bit sum with **`0x0440E075`** (compare instruction at
  file `0x5ae`: `81 7e f6 75 e0` / `81 7e f8 40 04`) and prints one line:
  `GOOD\n` (file `0x32df`) or `NO GOOD\r` (file `0x32d6`).

There is **no per-file checksum table** anywhere in the binary: the tool can say only
"all expected files exist and their combined byte-sum matches" or not. The earlier
static note that it printed GOOD/NO GOOD *per file* was wrong and is corrected in
[`tools/staging-triggers.md`](tools/staging-triggers.md) §2.

### 2.2 Was it ever run here before?
No. Git history shows only the static discovery commit `777ffa8` (2026-11-08,
`docs/tools/staging-triggers.md`); there is no prior execution log or command recipe in
the repo.

### 2.3 First run (2026-12-19, DOSBox-X)
A scratch copy of the asset tree was mounted read-only in DOSBox-X with stdout redirected
(`$VERIFY.EXE >> VERIFY.LOG`); the run needs ~20–30 s and no display
(`SDL_VIDEODRIVER=dummy`). Result on the current `BATTLETECH_CHI` set:
- all 91 entries resolved; 91 progress lines (44 disk-1 steps, then 47 disk-2 steps,
  2%…100% each);
- final **`NO GOOD`**;
- byte-sum **`0x0440E0EC`** vs expected **`0x0440E075`** = **delta `+0x77` (+119)**.
- Control: in the scratch copy, lowering one byte of `O3.ANM` by 119 (byte 51: `253→134`)
  makes the original `$VERIFY.EXE` print `GOOD`. That confirms the algorithm and the
  list/double-count model exactly.

**Resolved 2026-12-19 (pristine 1988 floppy archive found):** Archive.org item
`battletech-the-crescent-hawks-inception-1988-infocom-ms-dos` ("Archived from original floppy
disk"; zip md5 `d1b7d0a56276c5a3406cc25c8303d6c3`, local download SHA-256
`06c96ffc722e090812d841279b178c5fa8ff52e367b1131f4b2cbee3823ee897`, 79 extracted files)
supplies the clean 1988 set. Its `$VERIFY.EXE` is byte-identical to ours
(`b410e713…1e1a856d`), `verify_disk_qa.py` on its extracted files prints **`GOOD`**
(byte-sum `0x0440E075` exact), and every one of the 78 distinct listed files matches ours
byte-for-byte **except `BTECH.EXE`**. The entire `+119` discrepancy is one byte:
- packed offset **`0xD2DE`** (unpacked offset **`0x104DE`**): pristine `0x74` (`JZ +5`) vs
  ours `0xEB` (`JMP +5`); `235 − 116 = 119`.
- This is the known **training-quiz-bypass crack** already documented in
  [`combat-system.md`](combat-system.md) §25.6.12 ("The crack").
- Clean packed `BTECH.EXE` (152,429 B): SHA-256
  `615c7535dee64038c50aaa21a32012811e134bf0d743adf61ecd6b9d55034103`; its `exepack.exe -d`
  output (260,528 B): SHA-256
  `544484085eb73bd8a1554c45ab0490014c6c0727ecd6221feffc6884528853e4`.
- Our project copy (cracked): packed SHA-256
  `15a1712682cf1fe50ca9e6a68a4b31d3bef7912401915edf7bb6242be193562a`; unpacked working copy
  SHA-256 `e29007761fadd8679521d1fb1dc6b488f87c718ed8a4636cb4ffbe4bc4ed5306`, differing from
  the clean unpack only at `0x104DE`.

So the asset set is complete and exact apart from the intentional one-byte quiz patch;
`$VERIFY.EXE`'s aggregate caught it. No open discrepancy remains.

### 2.4 Host-side replica
[`tools/analysis/verify_disk_qa.py`](../tools/analysis/verify_disk_qa.py) reproduces the
same check without DOSBox-X: it parses the lists, names, lengths and constant from the
local `$VERIFY.EXE` (falling back to an embedded verified manifest), reports any missing
files, the per-entry byte sums, the aggregate delta, and `GOOD`/`NO GOOD` (exit 0/1).
Usage:

```bash
python3 tools/analysis/verify_disk_qa.py /path/to/game-assets --list
python3 tools/analysis/verify_disk_qa.py /path/to/game-assets --json
```

Result on `BATTLETECH_CHI`: 91 entries / 78 distinct files present, byte-sum
`0x0440e0ec`, delta `+119`, `NO GOOD` (same as the DOS run; the single byte is the quiz
crack). Pristine archive extraction prints `GOOD` (`0x0440e075` exact). This is a coarse completeness
and identity check, not a replacement for per-file fixtures/hashes; it does not cover
saves or files absent from the 1988 manifest.

## 3. Other author artifacts (summary)

The full byte-verified details are canonical in
[`tools/staging-triggers.md`](tools/staging-triggers.md) §"The authors' own bench":
- **`DEMOFILE`** — 1,023-byte attract-mode key macro (player/recorder; replay flag
  `[0x3938]`, cursor `0x2710`, data at `0x27B0`; seeds shared RNG `25 13 90`; recorder
  gate `[0x458C]` permanently 0 in the shipped build). We reuse the same play-back model
  in the C harness (`BldLink` scripted mode).
- **Startup selectors** — adapter 1–4 (normalized into `w4FBA`) and drive 1–3 (`[0x3FFE]`)
  are author video/disk test switches.
- **No debug menu/cheats:** zero DEBUG/TEST/CHEAT strings, no command-line parser, no
  function-key handlers; exactly one `int 16h` in the game EXE.
