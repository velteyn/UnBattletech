# Engine Fingerprint: BattleTech CHI vs Mines of Titan

> First cross-binary fingerprint of the shared Westwood engine
> (see `docs/engine/README.md`). Both are Westwood Associates titles:
> BattleTech: The Crescent Hawk's Inception (1988) and Mines of Titan (1989).

## Inputs

| Binary | Source | Size | SHA-256 |
|--------|--------|------|---------|
| `UNBTECH.exe` | BattleTech CHI — **locally created unpacked working copy** (derived from shipped `BTECH.EXE` via `exepack.exe -d`; not an original artifact) | 260528 | `e29007761fadd8679521d1fb1dc6b488f87c718ed8a4636cb4ffbe4bc4ed5306` |
| `TITAN.EXE` | Mines of Titan 1989 (authentic DOS, PLINK86 overlays) | 108192 | `603e7bab65dd29772d51e95715e156ffc8e662685d26764c867fb0a0939b37a5` |

Sibling binaries are kept locally under `original/siblings/` (gitignored).

## Packing status (checked before trusting the fingerprint)

Archive.org DOS releases are often EXEPACK-packed, so each binary was checked:

| Binary | Packed? | Evidence |
|--------|---------|----------|
| `BTECH.EXE` (BattleTech; project copy 152429 B sha256 `15a17126…`, pristine 1988 floppy 152429 B sha256 `615c7535…`) | **Yes (EXEPACK)** | `exepack.exe -d` reproduces the locally created `UNBTECH.exe` (`e2900776…` from project copy; pristine unpack `54448408…`, diff = one crack byte at `0x104DE`) |
| `TITAN.EXE` (Mines of Titan) | **No** | `exepack.exe` refuses it ("relocations before decompression are not supported"); readable strings; data tables byte-identical to BattleTech's |

**Unpack procedure**: `wine BATTLETECH_CHI/exepack.exe -d IN.EXE OUT.EXE` (the tool both packs and unpacks;
it errors out on non-EXEPACK files). BattleTech was unpacked this way; Mines of Titan needs no unpacking.
(Archive note: item `msdos_Mars_Saga_1988` is mislabeled — it contains Mines of Titan; the `0MHz` `.vhd`
holds the same files under `\MARSSAGA\`.) `UNBTECH.exe` in this repo is not a shipped file: it is the
project author's locally unpacked working copy (made because the packed original gave strange
tool results at the time).


## First shared run is engine DATA, not code

The largest run (`UNBTECH 0x1FBB5` / `TITAN 0xEF7B`, 299 bytes) is a repeating lookup table —
`00 00 00 00 01 01 01 01 … 0f 0f 0f 0f` (each colour value repeated 4×), preceded by
`08 09 0a 0b`/`0c 0d 0e 0f` runs and followed by `00 01 02 03`. This is an **EGA planar
expansion / colour-index table** in the renderer — shared engine data, confirming the engine
hypothesis independent of any code match.

## Identified shared engine routines (rendering segment 207F)

Relocation-normalised matching plus a Reko cross-reference identified the first shared
engine **code** (all in the rendering segment **207F**):

| Routine | Evidence | Role |
|---------|----------|------|
| Planar → chunky 8×8 cell reader — `UNBTECH 0x1BF0C` ↔ `TITAN 0x37EA` (Reko `fn207F_0313` family) | `mov dx,0x3CE; mov ax,0x0205; out dx,ax` (GC[5]=4-byte pair: mode data 0x02), `mov ax,8; out dx,ax` (GC[8]=0); then loops GC[4]=0..3 (read map select), `mov al,[si]; stosb` ×4 per row, 8 rows, source `DS=0xA800`, row source step 0x28, index stride 0x140=320 | 4-plane VGA/EGA → chunky cell extractor (live BattleTech runs EGA mode 0Dh planar, 320×200×16; live plane-select dump matches screenshot exactly) |
| 2-bit mask expansion — `UNBTECH 0x1C633` ↔ `TITAN 0x36C8` (Reko `207F:0A49`) | `mov dx,0xF00F`, masks `0xC0/0x30/0x0C/0x03`, `not al; stosb` | Write-mode-2 pixel plot |
| Framebuffer scroll — `UNBTECH 0x1BDD0` ↔ `TITAN 0x3778` | `add si,0x3E40; add di,0x7C80; rep movsw; sub si,0x80; sub di,0xC0` | Video page scroll |

**Conclusion**: the shared Westwood graphics core in segment `207F` performs **VGA/EGA
planar 4-plane operations** (read-map-select plane extraction, write-mode-2/set-reset
programming, 2-bit mask expansion, 320-byte-row/page scroll) plus text/tokenizer
routines. It is not evidence that BattleTech itself runs VGA mode 13h: the live EGA
session is BIOS mode 0Dh (320×200, 16-colour, 4 planes). The exact adapter uses in
TITAN are separate; the shared code is the planar/bitmap primitive layer.

## Function map (first pass)

File↔runtime mapping for BattleTech (verified 2026-12-17; bytes-first, Reko pseudo
labels are not a uniform linear map):

```
runtime_phys = file_offset - 0x1C30      # file = runtime_phys + 0x1C30
# e.g. fn1F3D_06C3 file 0x1AE93 -> runtime linear 0x19263
# Reko label 1F3D:06C3 linear 0x1FA93 -> runtime 0x19263 (= reko_linear - 0x6830)
```

| BattleTech runtime | Content | Shared with TITAN |
|--------------------|---------|-------------------|
| `207F:0313` (`fn207F_0313`) | planar 4-plane → chunky cell reader (GC read map select 0..3) | ✓ |
| `207F:0A47` | 2-bit mask expansion (`0xF00F`) | ✓ |
| ~`207F` | framebuffer scroll (`rep movsw`) | ✓ |
| ~`2385` region (~4 KB) | **MS C startup argv parser** at `207F:3000` (`cmp al,20h/09h/0Dh/22h/5Ch`) + EGA expansion tables + string tables (correction 2026-12-17: not a game text tokenizer) | ✓ |
| ~`3ED9–0x444D` | further shared code/data | ✓ |

So the shared engine module bundles the **planar EGA/VGA bitmap primitives** and the
**text/tokenizer + colour-table** code, all in/around segment `207F`. The largest single
shared block is data (tables), the code matches are the renderer and text routines.

## Shared-function map (25 functions)

Each shared run was mapped to its containing Reko function (via the file↔runtime mapping
above). **25 Reko functions share code with Mines of Titan**, overwhelmingly in the
rendering/text segment **207F**:

| Shared bytes | Function | Notes |
|--------------|----------|-------|
| 1051 | `fn207F_3EC4` | **32-bit right shift `DX:AX >> CL`** (MS C runtime helper), called from `fn207F_3D6C` |
| 347 | `fn207F_2FDC` | **MS C alloca / `__chkstk` stack probe** (confirmed Ghidra FIDB + code) |
| 305 | `fn207F_33D0` | **MS C stdio/open cluster** — INT 21h AH=3Dh file open; related `32F5/3308/3356/3580/366A/371E` = fclose/fseek/error mapping/fread(3Fh, CRLF/^Z translation)/fgets-like helper; `3308` writes `DS:0x52FC` |
| 160 | `fn207F_3D6C` | renderer caller of `fn207F_3EC4` |
| 145 | `fn1F3D_031C` | border/config — calls `fn207F_05D0` (writes seg-`246C` config `t0220/t0234`) |
| 106 | `fn207F_38FD` | **MS C heap allocator/free-list** (`[bx+2]` block scan, 0x3874/38E2/3A5E helpers) |
| 103 | `fn207F_3356` | MS C stdio helper (`fclose`/close family in the `32F5/3308/3356` cluster; exact split open) |
| 100 | `fn207F_3BDC` | **kbhit / console status helper** (INT 21h AH=0Bh; `[5366]` path), not renderer |
| 98 | `fn207F_0313` | **VGA write-mode-2 blitter** (confirmed) |
| 95 | `fn207F_3E62` | renderer |
| 92 | `fn207F_3580` | **stdio text-mode read** (INT 21h AH=3Fh + LF/^Z flag handling `[bx+5300]`) |
| 86 | `fn207F_39E0` | renderer |
| 85 | `fn207F_2368` | **format-02 column-major RLE decoder** (`DI+=0xA0` column walk) — confirms the format-02 core is shared; `22F8` row-major is not in the shared list |
| 85 | `fn207F_38E2` | renderer |
| 84 | `fn207F_366A` | **stdio line/buffer read helper** (fgets-like, uses 3Fh + CR/LF handling) |
| 74 | `fn207F_3B22` | renderer |
| 60 | `fn207F_3874` | renderer |
| 58 | `fn207F_01D7` | renderer |
| 55 | `fn1E56_01E7` | window 9-patch **shape-run stamper** (seg `1E56`) — stamps frame cells |
| 55 | `fn207F_3B68` | renderer |
| 53 | `fn1E56_0A3B` | 8×8 cell copy (planar `0313` on adapter2; word copies otherwise) |
| 52 | `fn207F_022A` | renderer |
| 52 | `fn207F_3E2E` | renderer |
| 50 | `fn207F_371E` | MS C stdio/string helper in the `33D0` cluster (exact role open) |
| 49 | `fn207F_0B40` | **vertical-retrace wait** (`in al,3DAh` bit 3; arg 1 = only wait end, else start+end) |

**Interpretation (corrected 2026-12-17)**: the 25 shared functions are a mix of
(a) the **MS C 5.x runtime library** statically linked into both titles — alloca/`__chkstk`
(`2FDC`), stdio (`33D0/3580/366A/38FD/3BDC/...`), 32-bit shift (`3EC4`), `0B8A` INT16 key
read, `0B40` retrace; and (b) **Westwood graphics/text code** in `207F` (`0313` planar
reads, `2368` format-02 RLE, `01D7`, `022A`, text/number helpers) plus the `1E56` window/text
system (`01E7/0A3B`) and `1F3D:031C`. The runtime-library matches are compiler artifacts,
not proof of a shared engine; the Westwood-specific shared surface is the planar
renderer/text/window code. The game-specific layer (story, combat, maps, economy) is not
shared.

## What is NOT shared: loader / RLE / input

Lowering the run threshold to 32 bytes found **no new segments** — every match stays in the
graphics/text core (segment `207F`), the MS C runtime library code in `207F`, or data
regions (`~2385–246E`, `3ED9–444D`). **Correction:** the docs' "coordinate primitive
(segment `1F6F`)" has no segment/code in the Reko corpus; the real coordinate primitives
are `207F:0971` (8-direction delta), `207F:1314`/`1DF8` (cursor↔tile index). In particular the **resource loader, RLE decompressor,
and input handlers do not match** between the two titles. The likely reason is that the
resource packaging differs:

- BattleTech: individual files (`BTTITLE.CMP`, `MAP.ICN`, `*.MTP`, `*.ANM`, `*.BLD`).
- Mines of Titan: packed archives (`DISK1.DAT`, `DISK2.DAT`, `DISKS.DAT`).

So Mines of Titan (a later engine revision) kept the **graphics/text core** but evolved the
loader/input. The shared surface is therefore the rendering + text subsystem, not the whole
engine.

## Method

Find maximal common byte runs between the two executables (rolling 32-byte
windows, skipping low-diversity windows), reported as `length, UNBTECH offset,
TITAN offset`. File offsets, not runtime segments.

## Result

**39 shared runs ≥ 48 bytes, 3451 bytes total.** The two games share
substantial engine code — a solid basis for cross-referencing subsystems.

| Length | UNBTECH offset | TITAN offset |
|--------|----------------|--------------|
| 299 | `0x1fbb5` | `0xef7b` |
| 200 | `0x1f00a` | `0xc788` |
| 166 | `0x1ed15` | `0xcf0d` |
| 160 | `0x1f981` | `0xca0b` |
| 145 | `0x1aaf7` | `0x9727` |
| 138 | `0x3f8d4` | `0x1a5ba` |
| 128 | `0x1ec5a` | `0xce52` |
| 105 | `0x1f0d4` | `0xc852` |
| 103 | `0x1ef53` | `0xc6d1` |
| 100 | `0x1f7f8` | `0xe20c` |
| 98 | `0x1bf0c` | `0x37ea` |
| 95 | `0x1fa55` | `0xc5b7` |
| 93 | `0x3af81` | `0xeb84` |
| 92 | `0x1f201` | `0xc97f` |
| 86 | `0x1f5e5` | `0xe6f7` |
| 85 | `0x1f4ea` | `0xe5fc` |
| 85 | `0x1df8a` | `0x91c0` |
| 84 | `0x1f2b8` | `0xcb06` |
| 81 | `0x3a1a1` | `0x18e11` |
| 74 | `0x1f712` | `0xc63c` |
| 70 | `0x3f488` | `0x19636` |
| 60 | `0x1f4a1` | `0xe56f` |
| 58 | `0x1c633` | `0x36c8` |
| 58 | `0x1bdd0` | `0x3778` |
| 57 | `0x1f54a` | `0xe65c` |
| 56 | `0x1bd0b` | `0x367a` |
| 55 | `0x3b027` | `0xec2e` |
| 55 | `0x1f75c` | `0xc242` |
| 55 | `0x19b60` | `0xabc8` |
| 54 | `0x3af43` | `0xeb3c` |
| 53 | `0x1edc6` | `0xcfbe` |
| 53 | `0x1a3d3` | `0xb596` |
| 52 | `0x1fa21` | `0xc9db` |
| 52 | `0x1be23` | `0x37b4` |
| 50 | `0x3aed7` | `0xea9e` |
| 50 | `0x1f30e` | `0xcb5c` |
| 49 | `0x1f594` | `0xe6a6` |
| 49 | `0x1c739` | `0x33f3` |
| 48 | `0x1e015` | `0x4f36` |

### Clusters

- **`UNBTECH ~0x1EC..–0x1FC..` ↔ `TITAN ~0x0C5..–0x0EF..`**: the largest cluster
  (16+ runs) — a core engine module (candidate: text renderer / resource tables /
  palette). Map with r2/Reko next.
- **`UNBTECH ~0x3A..–0x3F..` ↔ `TITAN ~0x18..–0x1A..`**: a second module
  (candidate: RLE/format or map routines).

## Next steps

1. Disassemble the shared runs (r2, 16-bit) and identify each engine routine.
2. Build the **shared vs game-specific function map** (the plan's key deliverable).
3. Obtain the DOS **Mars Saga (1988)** build too (closer in time to BattleTech than
   Mines of Titan) for a second cross-reference.
