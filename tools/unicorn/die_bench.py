#!/usr/bin/env python3
"""Unicorn testbench v2: original die roller (`017D:19F3`) and 2D6 (`017D:19DD`).

Extends tools/unicorn/rng_bench.py up one layer. What is emulated
----------------------------------------------------------------
`19F3` (die): `lcall 2FDC` (stack-alloc 2B) then loop
`lcall 187F:0BC0` (RNG) / `v = AX & 7` / `while (v > 5)` / `return v + 1`.
`19DD` (2D6): `lcall 2FDC` (alloc 0B probe), near-call `19F3` twice, add.
`2FDC` (alloca): pops the far return, `BX = SP - AX`, bounds-checks vs
`DS:[0x5334]`, moves SP, restores the return, `retf`. Pure stack arithmetic.

Load-bias compensation (same +0x17D rule as v1, asserted not assumed)
---------------------------------------------------------------------
The image spells far calls with LINK segments (`lcall 0x187F,...`); the DOS
loader relocates them to runtime (`0x187F + 0x17D = 0x19FC`). The bench copies
each proc to its TRUE runtime linear (`0x19FC0 + off`) and patches only the
`lcall` segment immediates `0x187F -> 0x19FC` (counts asserted: 19F3 x2,
19DD x1, 2FDC-slice x0). Near calls need no patching. 2FDC's `ljmp [0x5330]`
failure path is never taken: the harness pins `DS:[0x5334] = 0` (every
non-borrowing SP passes) and asserts `DS:[0x5330]` stays 0 afterwards.
`19DD`'s `cmp [0x15C]` branch is pinned 0 to skip the unknown `17C5:0002`
call (harness assumption, documented; live DS value open).

Usage:
    /mnt/data/opencode/venv-bt/bin/python tools/unicorn/die_bench.py
Exit 0 = all checks pass.
"""
import struct
import sys

from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UC_HOOK_CODE
from unicorn.x86_const import (
    UC_X86_REG_AX, UC_X86_REG_BX, UC_X86_REG_CX, UC_X86_REG_DX,
    UC_X86_REG_SI, UC_X86_REG_DI, UC_X86_REG_SP, UC_X86_REG_SS,
    UC_X86_REG_DS, UC_X86_REG_ES, UC_X86_REG_CS, UC_X86_REG_EIP,
)

from rng_bench import EXE, ES_RUNTIME_VAL, SI_STATE, replica_next, load_function

LINK_SEG = 0x187F           # link spelling in far-call immediates
RUNTIME_SEG = 0x19FC            # LINK_SEG + 0x17D load bias (187F module)
MOD017D = 0x017D               # 017D-module segment (runtime value in traces)
STACK_SEG = 0x4800
STACK_SP = 0x1000
DS_VAL = ES_RUNTIME_VAL        # harness choice: main DS (live value open)

# The 017D procs run as a CONTIGUOUS COPY below 64K (CS=0, never set by hand:
# manual CS writes do not move the code-segment base, but far calls/returns
# update it natively). Far-call targets stay at TRUE runtime linears.
ENTRY_BASE = 0x1000
SLICE_FILE = 0x4DDD            # 19DD head in the image
SLICE_LEN = 0x36               # 19DD (0x16) + 19F3 (0x20), adjacent
OFF_19DD = 0x00                # 19F3-19DD gap inside the slice
OFF_19F3 = 0x16
LIN_19DD = ENTRY_BASE + OFF_19DD
LIN_19F3 = ENTRY_BASE + OFF_19F3
LIN_2FDC = RUNTIME_SEG * 16 + 0x2FDC   # 0x1CF9C, true linear
LIN_0BC0 = RUNTIME_SEG * 16 + 0x0BC0   # 0x1AB80, true linear
STATE_LINEAR = DS_VAL * 16 + SI_STATE   # 0x3D540, same as v1
DS_5330 = DS_VAL * 16 + 0x5330
DS_5334 = DS_VAL * 16 + 0x5334
DS_015C = DS_VAL * 16 + 0x015C


def read_slice():
    """Read the contiguous 19DD+19F3 image bytes; assert heads and retfs."""
    with open(EXE, "rb") as f:
        f.seek(SLICE_FILE)
        raw = bytearray(f.read(SLICE_LEN))
    assert len(raw) == SLICE_LEN, "short read of 017D slice"
    assert raw[OFF_19DD] == 0x33, "19DD head changed -- re-derive"
    assert raw[OFF_19F3] == 0x55, "19F3 head changed -- re-derive"
    assert raw[OFF_19DD + 0x15] == 0xCB, "19DD retf moved -- re-derive"
    assert raw[OFF_19F3 + 0x1F] == 0xCB, "19F3 retf moved -- re-derive"
    return raw


def patch_lcalls(code, expected):
    """Relocate direct far-call segments LINK_SEG -> RUNTIME_SEG in place."""
    found = 0
    for i in range(len(code) - 4):
        if code[i] == 0x9A and code[i + 3] == 0x7F and code[i + 4] == 0x18:
            code[i + 3:i + 5] = struct.pack("<H", RUNTIME_SEG)
            found += 1
    assert found == expected, f"{found} lcall patches, expected {expected}"
    return code


class DieEmu:
    """Map procs at true runtime linears; run 19F3/19DD with crafted state."""

    def __init__(self):
        self.uc = Uc(UC_ARCH_X86, UC_MODE_16)
        self.uc.mem_map(ENTRY_BASE, 0x1000)   # 017D slice copy, CS=0
        self.uc.mem_map(0x1A000, 0x3000)      # 19FC module true linears
        self.uc.mem_map(0x38000, 0x6000)      # DS words + ES RNG state
        self.uc.mem_map(0x48000, 0x1000)      # stack
        entry = patch_lcalls(read_slice(), 3)  # 19DD x1 + 19F3 x2
        self.uc.mem_write(ENTRY_BASE, bytes(entry))
        with open(EXE, "rb") as f:            # 2FDC slice (no calls inside)
            f.seek(0x1EBCC)
            allo = f.read(0x13)
        assert allo[0] == 0x59 and allo[-1] == 0xCB, \
            "2FDC head/retf changed -- re-derive"
        self.uc.mem_write(LIN_2FDC, allo)
        self.uc.mem_write(LIN_0BC0, load_function())  # RNG, ES patched
        self._stop_at = 0
        self._stop = False
        self.uc.hook_add(UC_HOOK_CODE, self._hook)

    def _hook(self, uc, address, _size, _user):
        # Stop ONLY at the top-level proc's retf. 19DD near-calls 19F3, whose
        # far-retf would otherwise end a 2D6 run after die #1 (observed).
        if address == self._stop_at:
            self._stop = True
            uc.emu_stop()

    def run(self, entry_off, stop_off, state):
        """One top-level proc call; stops only at ITS retf (stop_off)."""
        uc = self.uc
        uc.mem_write(STATE_LINEAR, bytes(state))
        uc.mem_write(DS_5334, struct.pack("<H", 0x0000))
        uc.mem_write(DS_5330, struct.pack("<H", 0x0000))
        uc.mem_write(DS_015C, struct.pack("<H", 0x0000))
        sstop = STACK_SEG * 16 + STACK_SP
        uc.mem_write(sstop - 4, struct.pack("<H", 0x0000))
        uc.mem_write(sstop - 2, struct.pack("<H", 0x0000))
        regs = {UC_X86_REG_SS: STACK_SEG, UC_X86_REG_SP: STACK_SP - 4,
                UC_X86_REG_DS: DS_VAL, UC_X86_REG_ES: 0x0000,
                UC_X86_REG_CS: 0x0000,  # never set by hand (base quirk)
                UC_X86_REG_BX: 0x1234, UC_X86_REG_CX: 0x5678,
                UC_X86_REG_DX: 0x9ABC, UC_X86_REG_SI: 0xDEF0,
                UC_X86_REG_DI: 0x1357}
        for reg, val in regs.items():
            uc.reg_write(reg, val)
        self._stop_at = stop_off
        self._stop = False
        # until=0 (disabled): the retf hook is the only stop. A nonzero until
        # is unsafe here -- 19DD's span contains 19F3's bytes, so any until
        # inside the top proc is also a live code address that halts the run
        # early (observed: until=0x1017 stopped at 19F3+1).
        try:
            uc.emu_start(entry_off, 0, count=20000)
        except Exception as exc:  # noqa: BLE001
            return None, None, False, f"unicorn fault: {exc}"
        if not self._stop:
            return None, None, False, "retf not reached (EIP=%04x)" % \
                uc.reg_read(UC_X86_REG_EIP)
        ok = (uc.reg_read(UC_X86_REG_SI) == 0xDEF0
              and uc.reg_read(UC_X86_REG_DI) == 0x1357
              and uc.reg_read(UC_X86_REG_SP) == STACK_SP - 4)
        # BX is clobbered BY DESIGN (2FDC leaves BX = SP - AX); CX/DX are
        # consumed BY DESIGN (2FDC pops them as the far return address, pushes
        # them back: CX = return IP, DX = return CS). SI/DI survive; SP proves
        # the alloca balanced.
        if not ok:
            return None, None, False, "SI/DI/SP not preserved"
        if uc.mem_read(DS_5330, 2) != b"\x00\x00":
            return None, None, False, "2FDC took the failure path"
        ax = uc.reg_read(UC_X86_REG_AX)
        return ax & 0xFFFF, tuple(uc.mem_read(STATE_LINEAR, 3)), True, None


def replica_die(state):
    while True:
        b, state = replica_next(state)
        v = b & 7
        if v <= 5:
            return v + 1, state


def replica_2d6(state):
    a, state = replica_die(state)
    b, state = replica_die(state)
    return a + b, state


def main():
    emu = DieEmu()
    failures = 0

    for seed in ((0x04, 0x03, 0x02), (0x91, 0xB8, 0x9B)):
        # die roller: value + FULL state parity (rejection re-rolls advance it)
        state, faces = seed, set()
        for i in range(300):
            want, want_state = replica_die(state)
            got, got_state, _, err = emu.run(LIN_19F3, LIN_19F3 + 0x1F, state)
            if err or got != want or tuple(got_state) != want_state:
                print(f"FAIL die seed={bytes(seed).hex()} draw {i}: "
                      f"emu=({got}, {got_state}) port=({want}, {want_state}) "
                      f"{err or ''}")
                failures += 1
                break
            faces.add(got)
            state = want_state
        else:
            status = "faces=1-6" if faces == {1, 2, 3, 4, 5, 6} else \
                f"faces={sorted(faces)} MISSING"
            print(f"OK die seed={bytes(seed).hex()} 300/300 match, {status}")
            if faces != {1, 2, 3, 4, 5, 6}:
                failures += 1

        # 2D6: value + state parity, range 2..12
        state, lo, hi = seed, 99, -99
        for i in range(300):
            want, want_state = replica_2d6(state)
            got, got_state, _, err = emu.run(LIN_19DD, LIN_19DD + 0x15, state)
            if err or got != want or tuple(got_state) != want_state:
                print(f"FAIL 2d6 seed={bytes(seed).hex()} draw {i}: "
                      f"emu=({got}, {got_state}) port=({want}, {want_state}) "
                      f"{err or ''}")
                failures += 1
                break
            lo, hi = min(lo, got), max(hi, got)
            state = want_state
        else:
            print(f"OK 2d6 seed={bytes(seed).hex()} 300/300 match, "
                  f"range {lo}..{hi}")
            if not (2 <= lo and hi <= 12):
                failures += 1

    print("PASS" if failures == 0 else "FAILURES=%d" % failures)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
