# Reko vs Ghidra (via REA) vs r2ghidra — bake-off on three known-cold functions

Date 2026-12-10. Ghidra 12.2 via REA 7.0 (`rea decompile --provider ghidra`,
ephemeral, `--file-offset` addressing). r2ghidra (same Ghidra core, r2
front-end) via `/usr/local/bin/r2` 6.1.6 + `pdg`. Reko 0.12.2.0 corpus in
`reko/`. Ground truth: hand decode + Unicorn execution (`tools/unicorn/`).

## Scorecard

| Function | Reko | Ghidra-via-REA | r2ghidra (`pdg`) |
|---|---|---|---|
| `19F3` die (calls + loop) | Logic ✓, sig ✗ (phantom `si/di/ds` params, `segptr32` return) | ✓✓ clean `int __cdecl16far (void)`, correct | ✓ correct structure, file-space callees (`fcn.0001b7cc`, `fcn.000193b0` = link_phys); phantom params like Reko |
| `0BC0` RNG (carry chain) | ✓✓ empty signature, `__rcl/__rcr` carry-explicit, struct-typed state | ~ correct but `CONCAT11` soup, unrelocated `DAT_` segs | ~ correct, `void` sig, carry as bool/shift/mask on absolute link-space addrs (`0x3bd70/71/72`); no struct types |
| `2FDC` alloca + `ljmp [0x5330]` | ✓✓ exact pass-path model, indirect call modeled | ✗✗ blew past `retf`, fused 5+ following functions | ✗✗ identical failure (same core): jumptable warnings, fused functions |

Details: `reko/segments/UNBTECH_0800.c` (`fn0800_19F3`), `UNBTECH_207F.c`
(`fn207F_0BC0`, `fn207F_2FDC`); Ghidra outputs reproduced from live runs
2026-12-10 (19F3 clean; 0BC0 `CONCAT11`; 2FDC with jumptable warnings).

## Rules of thumb

1. **Reko stays primary** for this binary: 16-bit segments + MS C 5.0 detection
   + explicit carry/stack modeling + `Called from:` caller lists (0BC0's list
   matches our 26-site inventory — free cross-check).
2. **Ghidra-core is the second opinion** for control-flow-heavy routines where
   Reko's output is ambiguous — clean signatures (Reko threads phantom `Eq_5`
   register params). Either front-end (REA or r2ghidra) — same core, same
   blind spots.
3. **Never trust the Ghidra core past an indirect jump** in 16-bit code:
   `ljmp [mem]` fuses whatever follows into one monster function in BOTH
   front-ends (proven twice). Reko models the same construct correctly.
   If a Ghidra function looks 3x too long or calls `swi(0x21)`, check for a
   missed indirect branch first.
4. **Addressing**: REA wants `--file-offset` (its load segment is `0x1000`,
   relocations unapplied); **r2ghidra works in file/link space natively**
   (`fcn.000193b0` = our link_phys — cross-reference directly, no translation).
   Ephemeral REA mode leaves no footprint; lasting renames still go in
   notes/CSVs + the Reko side.
5. **r2ghidra install** (2026-12-10): `r2pm -ci r2ghidra` fails against r2 6.0.7
   (upstream tracks newer API) — 2-line compat patch in the r2pm cache
   (`sdb_const_getf` -> `snprintf`+`sdb_const_get`;
   `r_type_func_key` -> `r_str_newf("func.%s.args")`), then `make` in
   `~/.local/share/radare2/r2pm/git/r2ghidra/src/` (r2pm resets the tree on
   `-ci`, so patch AFTER its checkout or build manually). The build picks up
   r2 6.1.6 from `/usr/local`, so run it as `/usr/local/bin/r2` (plugin ABI
   must match; `/usr/bin/r2` 6.0.7 refuses it). Re-patch after any r2pm
   update of r2ghidra.

## FunctionID: MS C runtime detected via community FIDs (2026-12-10)

`moralrecordings/ghidra-fidb-dos-win16` ships prebuilt `msc500`/`msc510`
(MS C 5.0/5.1) `.fidb` files. Wired headless: `ghidra/scripts/AttachFidbs.java`
(`-preScript`, attaches a fidb dir) + persistent project `ghidra/projects/`
(gitignored — contains imported program bytes). Result on UNBTECH.exe:
**22 CRT functions named, 0 game-logic false positives** —
`__chkstk` (= our `2FDC` alloca helper — independent confirmation),
startup (`__ctermsub __nullcheck __setargv __setenvp __NMSG_TEXT/WRITE
__myalloc __dosretax`), DOS I/O (`_lseek _read _write`), heap
(`__nmalloc __amalloc __amexpand __amlink __amallocbrk _brkctl`), strings,
`__itoa __harderr`. Two `FID_conflict:` hits (`_strcat`, `__fstrcpy` =
msc500-vs-510 disagreement — a compiler-version signal, not an error).
`19F3/19DD/0BC0` correctly left as `FUN_` (Westwood's own code).
Address translation: Ghidra linear = link_phys + `0x10000`
(seg `0x287F` = load `0x1000` + link `0x187F`), so
file = ghidra_linear − `0xCC00`. `ghidra/scripts/ListLibFuncs.java` dumps the
name list (`-postScript`, `-noanalysis`).

Ruling out non-CRT libraries (2026-12-10): ALL ten fidbs were attached during
that run (Borland 2.0/3.x included) and only MS CRT matched — Borland negative.
Strings show no third-party markers (only MS CRT + Infocom/FASA copyrights).
MZ `e_ovno=0` (no overlays), no DOS extender, plain real-mode C startup. The 22
CRT functions sit in one contiguous file range `0x1EB62–0x1F872` (the linked
CRT subset); the other ~330 functions are Westwood's own code. Realistic next
detector for shared in-house code: sibling-title comparison (Mines of Titan —
README §5 archaeology), not more FIDBs. Building custom FIDs from period
`.LIB`s (winworldpc + OMF-loader dev branch, hours) only pays off with a named
candidate, and none emerged.

## The "FASA ASM module" question

There is none: `FASA` occurs only in the trademark string. Sweep of
`reko/UNBTECH_all.asm` (59K lines): 47 INTs are all DOS/BIOS API
(42×`21h`, 4×`10h`, 1×`16h`); port I/O is PIT/speaker init (`40h/43h/61h`);
2 `cli`/`sti` (entry stack setup); `rep movs/stos` + `xlat` are blit loops
that decompile as `<unknown>*` pointer loops in *both* tools. Zero `__asm`
blocks in 47K lines of Reko C. Everything decoded so far is compiler-shaped
MS C 5.x (frame pointers, `imul` strides, `cdq`+`idiv`, no `enter`/`leave`).

So no hand-written module exists to confuse either tool. The one real
Reko-confuser class found — computed/indirect jumps — is exactly where Reko
beats Ghidra here, not the reverse.

Note on `2FDC` specifically (2026-12-10): it is MS C 5.x's `alloca()` +
stack-overflow runtime helper (~25 call sites across all modules), and
`ljmp [0x5330]` jumps through the stack-overflow handler vector (the binary
contains the default handler's `- stack overflow` message). Not protection,
not game logic — compiler runtime. Ghidra fusing the abort/startup code
behind it is purely a static-analysis limitation with indirect jumps.
