#!/usr/bin/env python3
"""Unicorn testbench v3: combat table readers (`1465` hitloc + kick + cluster).

Covers the tables THEMSELVES (image bytes vs documented values) and the code
that reads them (slices of the post-fire path, executed under Unicorn).

Tables (all at ES=0x3858, byte-identical in the image, file = 0x3A1B0+off)
-------------------------------------------------------------------------
- row table  `0x2D11`: link->row (values 0..4 in the swept range)
- hitloc     `0x2E40`: code base; `FE 05` pad at [0..1], rows R0..R3 at +2
- kick       `0x2E43`: overlaps R0: `[0]+0x13=LL`, `[8]+0x18=RL`
- cluster    `0x2E5E`: code base, flat 93B; indices 0..15 are hitloc R2-tail /
  R3 / `01 01` (never addressed: min index 7*2+2 = 16)

Slices (one contiguous copy, file 0x16BBF, +0x103 bytes -> linear [0x93F,0xA42))
-----------------------------------------------------------------------------
H  093F-098D: link=`ES:[BX+0x396C]` (`FF`->fallback `ES:[BX+0x45B6]`);
   row=`[0x2D11]`[link-`[BP-96]`]; 2D6 via `lcall 0:19DD`;
   `AL=[0x2E40]`[row*11+2D6] -> `[BP-96]`. Stop {0x0990}.
K  0990-09EE (gated `[BP-72]==0x20`): link=`[0x7D*slot+0xC734|0xC34C]`
   (slot<4 | >=4); quotient=link/5 -> `[BP-124]` + `[0x3103]`; raw `0BC0`,
   override=`[0x2E43]`[`RNG&8`] -> `[BP-96]`. Stop {0x09F1} (gate and main
   both land here; distinguished by memory).
C  09F1-0A3C: SI=`0x11`*[`BP-72`]; bit7 -> `jmp 0CD3` (out of scope, must not
   fire); dmg=`[SI+0x2EE3]` -> `[BP-124]`; flag=`[SI+0x2EE4]`<=1 -> direct to
   0A42 (no draw); else 2D6, hits=`[0x2E5E]`[7*2D6+flag], total=hits*dmg.
   Stop {0x0A42}.

Layout (CS=0 everywhere; v2 CS-by-hand quirk)
---------------------------------------------
Code page [0,64K): 1465 slice at true offsets; 017D procs (19DD/19F3/2FDC)
and RNG at true offsets (no collisions: max 0x2FEE). `lcall 0,19DD` works
unpatched; the single `lcall 187F,*` (09D9) is patched to seg 0.
Data: one region [0x2A000,0x3E000) = 19DD scratch ([0x15C]) + story words +
link bytes (DS=ES=0x2A0F crafted) + tables + records + RNG state + [0x3103]
(ES=0x3858).
Records (`0x2EE3` area) are runtime-only: the bench crafts them per run
(the image holds pointers there, never read by these slices).

Usage:
    /mnt/data/opencode/venv-bt/bin/python tools/unicorn/tables_bench.py
Exit 0 = all checks pass.
"""
import struct
import sys

from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UC_HOOK_CODE
from unicorn.x86_const import (
    UC_X86_REG_AX, UC_X86_REG_BX, UC_X86_REG_CX, UC_X86_REG_DX,
    UC_X86_REG_SI, UC_X86_REG_DI, UC_X86_REG_SP, UC_X86_REG_BP,
    UC_X86_REG_SS, UC_X86_REG_DS, UC_X86_REG_ES, UC_X86_REG_CS,
    UC_X86_REG_EIP,
)

from rng_bench import EXE, replica_next, load_function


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

IMG = open(EXE, "rb").read()


def img(off, n):
    return IMG[0x3A1B0 + off:0x3A1B0 + off + n]


ROWT = img(0x2D11, 32)
HIT = img(0x2E40, 64)
CLUS = img(0x2E5E, 93)
assert len(CLUS) == 93, "cluster table size changed"

# The tables themselves: image bytes vs documented values.
R0 = [0x12, 0x13, 0x11, 0x11, 0x13, 0x12, 0x15, 0x17, 0x16, 0x18, 0x14]
R1 = [0x15, 0x16, 0x16, 0x18, 0x17, 0x15, 0x12, 0x13, 0x11, 0x11, 0x14]
R2 = [0x1A, 0x16, 0x16, 0x18, 0x1B, 0x1A, 0x19, 0x13, 0x11, 0x11, 0x14]
R3 = [0x17, 0x18, 0x16, 0x16, 0x18, 0x17, 0x15, 0x12, 0x11, 0x13, 0x14]
assert list(HIT[2:13]) == R0, "R0 changed"
assert list(HIT[13:24]) == R1, "R1 changed"
assert list(HIT[24:35]) == R2, "R2 changed"
assert list(HIT[35:46]) == R3, "R3 changed"
assert HIT[3] == 0x13 and HIT[11] == 0x18, "kick bytes changed"
assert CLUS[16] == 0x01, "cluster min-index byte changed"

SLICE_FILE = 0x16BBF          # 1465:093F in the image
SLICE_LEN = 0x103             # 093F..0A41
ENTRY_H, STOP_H = 0x093F, {0x0990}
ENTRY_K, STOP_K = 0x0990, {0x09F1}
ENTRY_C, STOP_C = 0x09F1, {0x0A42}

DS_VAL = 0x2A0F
ES_TAB = 0x3858
STACK_SEG = 0x4800
STACK_SP = 0x1000
STATE_LINEAR = 0x3858 * 16 + 0x4FC0


def ds(off):
    return DS_VAL * 16 + off


def es(off):
    return ES_TAB * 16 + off


class TablesEmu:
    def __init__(self):
        self.uc = Uc(UC_ARCH_X86, UC_MODE_16)
        self.uc.mem_map(0, 0x10000)
        self.uc.mem_map(0x2A000, 0x14000)  # story + words + tables + state
        self.uc.mem_map(0x48000, 0x1000)
        with open(EXE, "rb") as f:
            f.seek(SLICE_FILE)
            sl = bytearray(f.read(SLICE_LEN))
        assert len(sl) == SLICE_LEN and sl[0] == 0x8E, \
            "1465 slice head changed -- re-derive"
        assert sl.count(0x9A) == 3, "lcall count changed -- re-derive"
        patched = 0
        for i in range(len(sl) - 4):
            if sl[i] == 0x9A and sl[i + 3] == 0x7F and sl[i + 4] == 0x18:
                sl[i + 3:i + 5] = struct.pack("<H", 0)
                patched += 1
        assert patched == 1, "187F lcall patch count changed"
        assert sl[0x51] == 0x83 and sl[0xB2] == 0xB8, \
            "slice stop anchors changed -- re-derive"
        self.uc.mem_write(0x093F, bytes(sl))
        # 017D procs + RNG at true offsets (CS=0).
        with open(EXE, "rb") as f:
            f.seek(0x4DDD)
            dd = f.read(0x16)
            f.seek(0x4DF3)
            d1 = f.read(0x20)
            f.seek(0x1EBCC)
            a2 = f.read(0x13)
        assert dd[0] == 0x33 and dd[-1] == 0xCB
        assert d1[0] == 0x55 and d1[-1] == 0xCB
        assert a2[0] == 0x59 and a2[-1] == 0xCB
        dd = bytearray(dd)
        d1 = bytearray(d1)
        n = 0
        for code in (dd, d1):
            for i in range(len(code) - 4):
                if code[i] == 0x9A and code[i + 3] == 0x7F \
                        and code[i + 4] == 0x18:
                    code[i + 3:i + 5] = struct.pack("<H", 0)
                    n += 1
        assert n == 3, "017D 187F-lcall patch count changed -- re-derive"
        self.uc.mem_write(0x19DD, bytes(dd))
        self.uc.mem_write(0x19F3, bytes(d1))
        self.uc.mem_write(0x2FDC, bytes(a2))
        self.uc.mem_write(0x0BC0, load_function())
        # Real image bytes for everything the slices READ (the bench crafts
        # only what the runtime builds: records + link bytes + segment words).
        self.uc.mem_write(es(0x2D11), bytes(ROWT))
        self.uc.mem_write(es(0x2E40), bytes(HIT))
        self.uc.mem_write(es(0x2E5E), bytes(CLUS))
        self._stop = set()
        self._stop_at = set()
        self.uc.hook_add(UC_HOOK_CODE, self._hook)

    def _hook(self, uc, address, _size, _user):
        if address in self._stop_at:
            self._stop = True
            uc.emu_stop()

    def run(self, entry, stops, frame, segwords, extra_writes, state, bx,
            si_want=0xDEF0):
        """One slice run. frame: {bp_minus_off: word}; segwords: {ds_off: seg}.
        extra_writes: [(linear, bytes)]. Returns (AX, frame_out, mem_out, err).
        frame_out: full [BP-0x7C..BP] words; mem_out: {label: word} reads."""
        uc = self.uc
        bp = STACK_SEG * 16 + STACK_SP - 4
        for off in (0x46, 0x54, 0x60, 0x48, 0x02, 0x7C):
            uc.mem_write(bp - off, struct.pack("<H", frame.get(off, 0xCAFE)))
        for off, val in segwords.items():
            uc.mem_write(ds(off), struct.pack("<H", val))
        for addr, data in extra_writes:
            uc.mem_write(addr, data)
        uc.mem_write(STATE_LINEAR, bytes(state))
        sstop = STACK_SEG * 16 + STACK_SP
        uc.mem_write(sstop - 4, b"\x00\x00")
        uc.mem_write(sstop - 2, b"\x00\x00")
        # BP = SP: the slices address the CALLER's frame ([bp-0x60] etc.),
        # so the bench must provide it (v1/v2 procs set BP themselves).
        for reg, val in ((UC_X86_REG_SS, STACK_SEG),
                         (UC_X86_REG_SP, STACK_SP - 4),
                         (UC_X86_REG_BP, STACK_SP - 4),
                         (UC_X86_REG_DS, DS_VAL),
                         (UC_X86_REG_ES, 0), (UC_X86_REG_CS, 0),
                         (UC_X86_REG_BX, bx),
                         (UC_X86_REG_CX, 0x5678), (UC_X86_REG_DX, 0x9ABC),
                         (UC_X86_REG_SI, 0xDEF0), (UC_X86_REG_DI, 0x1357)):
            uc.reg_write(reg, val)
        self._stop_at = set(stops)
        self._stop = False
        try:
            uc.emu_start(entry, 0, count=20000)
        except Exception as exc:  # noqa: BLE001
            return None, {}, {}, None, f"unicorn fault: {exc}"
        if not self._stop:
            return None, {}, {}, None, "stop not reached (EIP=%04x)" % \
                uc.reg_read(UC_X86_REG_EIP)
        if uc.reg_read(UC_X86_REG_SP) != STACK_SP - 4:
            return None, {}, {}, None, "stack unbalanced (SP=%04x)" % \
                uc.reg_read(UC_X86_REG_SP)
        # SI is an OUTPUT of the C slice (SI = 0x11*weapon); elsewhere canary.
        if (uc.reg_read(UC_X86_REG_SI), uc.reg_read(UC_X86_REG_DI)) != \
                (si_want, 0x1357):
            return None, {}, {}, None, \
                f"SI/DI wrong (SI={uc.reg_read(UC_X86_REG_SI):04x})"
        out = {}
        for off in (0x46, 0x54, 0x60, 0x7C):
            out[off] = struct.unpack(
                "<H", uc.mem_read(bp - off, 2))[0]
        mem = {"q3103": struct.unpack("<H", uc.mem_read(es(0x3103), 2))[0]}
        state = tuple(uc.mem_read(STATE_LINEAR, 3))
        return uc.reg_read(UC_X86_REG_AX) & 0xFFFF, out, mem, state, None


SEGS_H = {0x563C: DS_VAL, 0x5666: DS_VAL, 0x5668: ES_TAB}
SEGS_K = {0x5648: DS_VAL, 0x5652: ES_TAB}
SEGS_C = {0x5652: ES_TAB, 0x566C: ES_TAB}
SEGS_ALL = {0x563C: DS_VAL, 0x5666: DS_VAL, 0x5668: ES_TAB,
            0x566A: ES_TAB, 0x5648: DS_VAL, 0x5652: ES_TAB, 0x566C: ES_TAB}


def replica_hitloc(linkval, base, state):
    row = ROWT[(linkval - base) & 0xFFFF]
    d6, state = replica_2d6(state)
    return HIT[row * 11 + d6], state


def replica_kick(linkbyte, state):
    q = linkbyte // 5
    b, state = replica_next(state)
    return HIT[(b & 8) + 3], q, state


def replica_cluster(dmg, flag, state):
    if flag <= 1:
        return dmg, state, False
    d6, state = replica_2d6(state)
    return CLUS[7 * d6 + flag] * dmg, state, True


def main():
    emu = TablesEmu()
    failures = 0
    counts = {"H": 0, "K": 0, "Kg": 0, "C": 0}

    def check(name, cond, detail=""):
        nonlocal failures
        if not cond:
            print(f"FAIL {name} {detail}")
            failures += 1

    # H: link sweep incl 0xFF fallback; BX=0 and 0x100 (both addrs crafted).
    for seed in ((0x04, 0x03, 0x02), (0x91, 0xB8, 0x9B)):
        state = seed
        for bx in (0x0000, 0x0100):
            for link in list(range(0x11, 0x1C)) + [0xFF]:
                fb = 0x15
                lv = fb if link == 0xFF else link
                writes = [(ds(0x396C + bx), bytes([link])),
                          (ds(0x45B6 + bx), bytes([fb]))]
                ax, out, mem, state2, err = emu.run(
                    ENTRY_H, STOP_H, {0x60: 0x11}, SEGS_ALL, writes,
                    state, bx)
                want, want_state = replica_hitloc(lv, 0x11, state)
                check(f"H seed={bytes(seed).hex()} bx={bx:#x} link={link:#x}",
                      err is None and ax == want and state2 == want_state,
                      f"emu=({ax}, {state2}) port=({want}, {want_state}) {err or ''}")
                if err is None and ax == want:
                    counts["H"] += 1
                state = want_state

    # K: slot x linkbyte; quotient + override + [0x3103]; gate run.
    for seed in ((0x04, 0x03, 0x02), (0x91, 0xB8, 0x9B)):
        state = seed
        for slot in (0, 3, 4, 7):
            for linkbyte in (0x11, 0x15, 0x1B):
                addr = 0x7D * slot + (0xC734 if slot < 4 else 0xC34C)
                writes = [(ds(addr), bytes([linkbyte])),
                          (es(0x3103), b"\xFE\xCA")]
                ax, out, mem, state2, err = emu.run(
                    ENTRY_K, STOP_K,
                    {0x48: 0x20, 0x02: slot, 0x60: 0xCAFE, 0x7C: 0xCAFE},
                    SEGS_ALL, writes, state, 0x1234)
                want, q, want_state = replica_kick(linkbyte, state)
                check(f"K seed={bytes(seed).hex()} slot={slot} link={linkbyte:#x}",
                      err is None and out[0x60] == want and out[0x7C] == q
                      and (mem["q3103"] & 0xFF) == q and state2 == want_state,
                      f"emu=({out.get(0x60)}, {out.get(0x7C)}, {mem}, {state2}) "
                      f"port=({want}, {q}, {want_state}) {err or ''}")
                if err is None and out[0x60] == want:
                    counts["K"] += 1
                state = want_state
        # gate: weapon != 0x20 skips everything (no draws, memory untouched).
        ax, out, mem, state2, err = emu.run(
            ENTRY_K, STOP_K,
            {0x48: 0x10, 0x02: 0, 0x60: 0xCAFE, 0x7C: 0xCAFE},
            SEGS_ALL, [(es(0x3103), b"\xFE\xCA")], state, 0x1234)
        check(f"K-gate seed={bytes(seed).hex()}",
              err is None and out[0x60] == 0xCAFE and out[0x7C] == 0xCAFE
              and mem["q3103"] == 0xCAFE and state2 == state,
              f"gate leaked: {out} {mem} {state2} {err or ''}")
        if err is None and out[0x60] == 0xCAFE:
            counts["Kg"] += 1

    # C: flag sweep (1 = direct, 2..8 = cluster) + idx extremes.
    for seed in ((0x04, 0x03, 0x02), (0x91, 0xB8, 0x9B)):
        state = seed
        for idx, flag in [(f, f) for f in range(1, 9)] + [(0, 5), (7, 5)]:
            dmg = 2 + 3 * (flag % 2)
            rec = es(idx * 0x11 + 0x2EE3)
            writes = [(rec, bytes([dmg, flag]))]
            ax, out, mem, state2, err = emu.run(
                ENTRY_C, STOP_C, {0x48: idx, 0x7C: 0xCAFE},
                SEGS_ALL, writes, state, 0x1234, si_want=idx * 0x11)
            want, want_state, drew = replica_cluster(dmg, flag, state)
            check(f"C seed={bytes(seed).hex()} idx={idx} flag={flag}",
                  err is None and out[0x7C] == want and state2 == want_state,
                  f"emu=({out.get(0x7C)}, {state2}) port=({want}, {want_state}) "
                  f"{err or ''}")
            if err is None and out[0x7C] == want:
                counts["C"] += 1
            state = want_state

    print(f"OK H {counts['H']}/48 hitloc  K {counts['K']}/24 kick "
          f"({counts['Kg']}/2 gate)  C {counts['C']}/20 cluster")
    print("PASS" if failures == 0 else "FAILURES=%d" % failures)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
