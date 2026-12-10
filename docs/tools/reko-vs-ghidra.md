# Reko vs Ghidra (via REA) — bake-off on three known-cold functions

Date 2026-12-10. Ghidra 12.2 via REA 7.0 (`rea decompile --provider ghidra`,
ephemeral, `--file-offset` addressing). Reko 0.12.2.0 corpus in `reko/`.
Ground truth: hand decode + Unicorn execution (`tools/unicorn/`).

## Scorecard

| Function | Reko | Ghidra | Winner |
|---|---|---|---|
| `19F3` die (calls + loop) | Logic ✓, signature ✗ (phantom `si/di/ds` params, `segptr32` return) | ✓✓ clean `int __cdecl16far (void)`, correct calls + loop | **Ghidra** |
| `0BC0` RNG (carry chain) | ✓✓ empty signature, `__rcl/__rcr` carry-explicit, struct-typed state (`seg3EDB->t4FC0/1/2`) | ~ correct but `CONCAT11` soup, `DAT_` refs with unrelocated segments | **Reko** |
| `2FDC` alloca + `ljmp [0x5330]` | ✓✓ exact pass-path model (`fp+4-ax`, bounds vs `[0x5334]`), indirect call modeled as `Mem[0x5330:segptr32]()` | ✗✗ blew past `retf`, fused 5+ following functions into one monster (`swi(0x21)`, `unaff_*` garbage) | **Reko, by a mile** |

Details: `reko/segments/UNBTECH_0800.c` (`fn0800_19F3`), `UNBTECH_207F.c`
(`fn207F_0BC0`, `fn207F_2FDC`); Ghidra outputs reproduced from live runs
2026-12-10 (19F3 clean; 0BC0 `CONCAT11`; 2FDC with jumptable warnings).

## Rules of thumb

1. **Reko stays primary** for this binary: 16-bit segments + MS C 5.0 detection
   + explicit carry/stack modeling + `Called from:` caller lists (0BC0's list
   matches our 26-site inventory — free cross-check).
2. **Ghidra is the second opinion for control-flow-heavy routines** where Reko's
   output is ambiguous — especially to get clean signatures (Reko threads
   phantom `Eq_5` register params; Ghidra infers `(void)` correctly).
3. **Never trust Ghidra past an indirect jump** in 16-bit code: `ljmp [mem]`
   breaks its CFG and it linearly absorbs whatever follows. Reko models the
   same construct correctly. If a Ghidra function looks 3× too long or calls
   `swi()`, check for a missed indirect branch first.
4. **Address via `--file-offset`** (stable). Ghidra loads MZ at segment `0x1000`,
   so its linears never match runtime linears; its own profile warns
   relocations stay unapplied (`DAT_46db_*` = raw link segments).
5. Ephemeral mode: no footprint, no persistent names. Lasting renames still
   live in notes/CSVs + the Reko side.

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
