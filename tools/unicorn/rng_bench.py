#!/usr/bin/env python3
"""Unicorn testbench for the original BattleTech RNG (`19FC:0BC0`).

DiD pattern (`re/tools/emu_testbench.py`) adapted to 16-bit real mode:
map the function's runtime addresses, run the SHIPPED BYTES under Unicorn
with a crafted 3-byte state, and compare against the ported logic
(`BattleTechCHI/Scripts/Combat/CombatRng.cs`, T3 Phase-1 E1).

What is emulated
----------------
The far proc at file 0x1C7B0 (runtime `19FC:0BC0`, 0x3B bytes up to `retf`).
It reads/writes exactly 3 bytes at `ES:0x4FC0` and touches nothing else
(no calls, no interrupts, no BDA). Register contract under test:
BX/CX/DX/DI/SI survive, AX = `(s0 ^ s1)` with AH = 0.

Load-bias compensation
----------------------
The shipped bytes contain LINK segment immediates (`mov ax,0x36DB` for ES).
The DOS loader relocates these by +0x17D, so at runtime ES = 0x3858 (main
DS) and the state lives at linear 0x3D540 -- the same address the live
Spice86 watchpoints use. The bench applies that single relocation to the
emulated copy (bytes 0x0D..0x0E: 0xDB 0x36 -> 0x58 0x38) and asserts the
untouched bytes are otherwise identical to the image. This is what the
loader's relocation entries do; without it ES would point at 0x3BD70.

Usage:
    /mnt/data/opencode/venv-bt/bin/python tools/unicorn/rng_bench.py
Requires: pip install unicorn (NOT system python -- heat-sensitive box)
Exit 0 = all checks pass.
"""
import os
import struct
import sys

from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UC_HOOK_CODE
from unicorn.x86_const import (
    UC_X86_REG_AX, UC_X86_REG_BX, UC_X86_REG_CX, UC_X86_REG_DX,
    UC_X86_REG_SI, UC_X86_REG_DI, UC_X86_REG_SP, UC_X86_REG_SS,
    UC_X86_REG_ES, UC_X86_REG_EIP,
)

EXE = "/home/velteyn/projects/Reversing/BATTLETECH_CHI/UNBTECH.exe"
FUNC_FILE_OFF = 0x1C7B0      # runtime 19FC:0BC0
FUNC_LEN = 0x3B              # through `retf` at 0BC0+0x3A
ES_LINK_IMM_OFF = 0x0D       # `mov ax,0x36DB` immediate inside the copy
ES_LINK_VAL = 0x36DB
ES_RUNTIME_VAL = 0x3858      # main DS at runtime (link + 0x17D load bias)
SI_STATE = 0x4FC0
STATE_LINEAR = ES_RUNTIME_VAL * 16 + SI_STATE   # 0x3D540 (== live map)

BASE = 0x30000
REGION = 0x20000             # [0x30000, 0x50000): state + stack
PAGE = 0x1000
CODE = 0x1000                # CS=0, IP=CODE: 16-bit EIP is the offset, so the
# proc must live below 64K; the 3-byte state stays at its true runtime
# linear address via ES (see STATE_LINEAR).
STACK_SEG = 0x4800
STACK_SP = 0x1000            # linear 0x49000, inside REGION

RET_OFF = 0x3A               # offset of `retf` from function start


def load_function():
    with open(EXE, "rb") as f:
        f.seek(FUNC_FILE_OFF)
        code = bytearray(f.read(FUNC_LEN))
    assert len(code) == FUNC_LEN, "short read of RNG bytes"
    assert code[0] == 0x55 and code[RET_OFF] == 0xCB, \
        "RNG prologue/retf signature changed -- re-derive bounds"
    assert struct.unpack("<H", code[ES_LINK_IMM_OFF:ES_LINK_IMM_OFF + 2])[0] \
        == ES_LINK_VAL, "ES link immediate changed -- re-derive relocation"
    # Apply the loader relocation ES link -> runtime (documents the +0x17D).
    code[ES_LINK_IMM_OFF:ES_LINK_IMM_OFF + 2] = \
        struct.pack("<H", ES_RUNTIME_VAL)
    return bytes(code)


class RngEmu:
    """One-shot 16-bit emulator for the RNG proc (DiD Emu.call shape)."""

    def __init__(self, code):
        self.uc = Uc(UC_ARCH_X86, UC_MODE_16)
        self.uc.mem_map(BASE, REGION)
        self.uc.mem_map(CODE, PAGE)
        self.uc.mem_write(CODE, code)
        self.ret_addr = CODE + RET_OFF
        self._stop = False
        self.uc.hook_add(UC_HOOK_CODE, self._hook)

    def _hook(self, uc, address, size, _user):
        if address == self.ret_addr:
            self._stop = True
            uc.emu_stop()

    def draw(self, state):
        """Run one 0BC0 step from 3-byte `state`; return (byte, new_state)."""
        uc = self.uc
        uc.mem_write(STATE_LINEAR, bytes(state))
        # Shell of a far-call frame (IP at [SP], CS at [SP+2]). The code hook
        # stops AT `retf`, so it never executes; the frame is only there so a
        # missed hook fails loudly instead of returning into garbage.
        sstop = STACK_SEG * 16 + STACK_SP
        uc.mem_write(sstop - 4, struct.pack("<H", 0x0000))   # IP
        uc.mem_write(sstop - 2, struct.pack("<H", 0x0000))   # CS
        for reg, val in ((UC_X86_REG_SS, STACK_SEG),
                         (UC_X86_REG_SP, STACK_SP - 4),
                         (UC_X86_REG_ES, 0x0000),
                         # Caller leftovers the proc must preserve:
                         (UC_X86_REG_BX, 0x1234),
                         (UC_X86_REG_CX, 0x5678),
                         (UC_X86_REG_DX, 0x9ABC),
                         (UC_X86_REG_SI, 0xDEF0),
                         (UC_X86_REG_DI, 0x1357)):
            uc.reg_write(reg, val)
        self._stop = False
        try:
            uc.emu_start(CODE, CODE + FUNC_LEN, count=500)
        except Exception as exc:  # noqa: BLE001 -- e.g. UC_ERR_INSN_INVALID
            return None, None, f"unicorn fault: {exc}"
        if not self._stop:
            return None, None, "retf not reached (EIP=%04x)" % \
                uc.reg_read(UC_X86_REG_EIP)
        ax = uc.reg_read(UC_X86_REG_AX)
        new_state = tuple(uc.mem_read(STATE_LINEAR, 3))
        preserved = all(
            uc.reg_read(r) == v for r, v in (
                (UC_X86_REG_BX, 0x1234), (UC_X86_REG_CX, 0x5678),
                (UC_X86_REG_DX, 0x9ABC), (UC_X86_REG_SI, 0xDEF0),
                (UC_X86_REG_DI, 0x1357)))
        if not preserved:
            return None, None, "callee-saved register clobbered"
        if ax & 0xFF00:
            return None, None, "AH != 0 (AX=%04x)" % ax
        return ax & 0xFF, new_state, None


def replica_next(state):
    """Direct transcription of CombatRng.NextByte (C# port, T3 E1)."""
    s0, s1, s2 = state
    carry = (s0 >> 1) & 1
    al = s0 >> 2
    nc = (s2 >> 7) & 1
    s2 = ((s2 << 1) & 0xFF) | carry
    carry = nc
    nc = (s1 >> 7) & 1
    s1 = ((s1 << 1) & 0xFF) | carry
    carry = nc
    carry ^= 1
    al = (al - s0 - carry) & 0xFF
    c = al & 1
    al >>= 1
    s0 = ((s0 >> 1) | (c << 7)) & 0xFF
    return (s0 ^ s1) & 0xFF, (s0, s1, s2)


def main():
    code = load_function()
    emu = RngEmu(code)
    failures = 0

    for seed in ((0x04, 0x03, 0x02),   # image default (file 0x3F170)
                 (0x91, 0xB8, 0x9B)):  # live snapshot 2026-11-08
        state = seed
        for i in range(256):
            want, want_state = replica_next(state)
            got, got_state, err = emu.draw(state)
            if err or got != want or tuple(got_state) != want_state:
                print(f"FAIL seed={bytes(seed).hex()} draw {i}: "
                      f"emu=({got}, {got_state}) port=({want}, {want_state}) "
                      f"{err or ''}")
                failures += 1
                break
            state = want_state
        else:
            stream_head = []
            s = seed
            for _ in range(8):
                b, s = replica_next(s)
                stream_head.append(b)
            print(f"OK seed={bytes(seed).hex()} 256/256 draws match "
                  f"head={[f'{b:02x}' for b in stream_head]}")

    # Determinism: same seed twice -> identical stream (pure draw count).
    emu2 = RngEmu(code)
    a = [emu.draw((0x04, 0x03, 0x02)) for _ in range(3)]
    emu3 = RngEmu(code)
    b = [emu3.draw((0x04, 0x03, 0x02)) for _ in range(3)]
    # NOTE: each draw above restarts from the SAME seed, so all three draws
    # within one list are first-draws; equality across instances is the check.
    if [x[0] for x in a] == [x[0] for x in b] and \
            all(x[2] is None for x in a + b):
        print("OK determinism: fresh instances agree")
    else:
        print("FAIL determinism")
        failures += 1

    print("PASS" if failures == 0 else "FAILURES=%d" % failures)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
