#!/usr/bin/env python3
"""Unicorn testbench v4: per-shot OPEN draw sites (`1465` combat path).

Extends tools/unicorn/tables_bench.py (H/K/C slices) and tn_bench.py
(slice A + to-hit gates) to the OPEN per-shot RNG draw sites, same proven
pattern: one CS=0 page, shipped bytes at true offsets, ES/DS crafted per run,
per-slice top-level stops, no collisions. No emulator use (shipped bytes only).

Anchor (VERIFIED, not copied blindly)
-------------------------------------
tables_bench asserts 1465:093F at file 0x16BBF. This bench re-derives
BASE = 0x16BBF - 0x093F = 0x16280 and cross-checks it against the independent
tn_bench anchor (slice-A head `8b46a4d1` at BASE+0x0297 = file 0x16517).
Every site file offset below = BASE + linear; each is asserted byte-exact.

Per-site draw-count table (every number from executed slices; roller 19DD =
017D:19DD 2D6 = die()+die(), each die = 1 + R raw draws, R = rejections while
(b&7) > 5, unbounded in theory; raw = single 19FC:0BC0 draw, always exactly 1)
--------------------------------------------------------------------------------
site            roller  draws-if-taken (raw 0BC0)   gate (all executed)        consumer (executed + bytes)
1465:07D9       19DD    1x2D6 = 2+R (obs max 7)      middle-slot path ONLY      cmp AX,[BP-48]: AX<TN -> 07E3
  (doc "07DE" =   (TN confirm, NOT build: slice      (slots 4..11/16+; slots     "Missed!" 0x3ECD + zero hit/loop;
  the cmp after    reads TN, never writes it;        0-3/12-15 jmp 091D over    else 084B "Hit!" 0x3ED6 + damage
  the call)       slice A draws 0, re-proven here)   this site)                 loop. Same rule as 0A42.
1465:0971       19DD    1x2D6 = 2+R (obs max 7)      091D path, ALWAYS           CX=roll; BX=11*row+roll ->
  (doc "0976")    (hitloc; tables_bench H slice,      (slots 0-3/12-15)          [0x2E40] -> [BP-96]. (H 48/48
  call                                       reused for the e2e chain)         proven in tables_bench.)
1465:09D9       raw     exactly 1 (no loop in         kick ONLY ([BP-72]==0x20;  BX=AX&8 -> [0x2E43][BX] ->
  raw 0BC0        bytes; hook-counted 1/0)        slot<4 vs >=4 link select)  [BP-96] override (+quotient,
                  (tables_bench K slice)                                       [0x3103]). Non-kick: 0 draws.
1465:0A1A       19DD    1x2D6 = 2+R (obs max 7)      flag=[SI+0x2EE4] > 1        BX=7*roll+flag -> [0x2E5E] ->
  (doc "0A1F" =   (cluster; gate slice 0A12         (0A12 cmp+jna pins it;       x dmg -> [BP-124] hits-total.
  mov CX,7 after  decides 0A1A vs 0A42)              flag<=1 skips, 0 draws)     flag<=1: single-shot, no draw.
  the call)
1465:0A42       19DD    1x2D6 = 2+R (obs max 7)      ALWAYS (091D path; fall-    cmp AX,[BP-48] (TN + >>3 term
  (doc "0A47")    (to-hit; tn_bench slice B          through + 0A18-skip both     added at 092E): AX<TN -> 0A4F
                  shape)                            land here)                  "Missed!" 0x3EDE; else 0B23 Hit!
1465:1E52       19DD    1x2D6 = 2+R (obs max 7)      1E46 proc fires ONLY via     [BP-2]=roll; roll in [5,9] ->
  (tail, inside    (only 19DD in 1465:12C7..1F60;   miss-path scratch chain      skip to epilogue (no-op);
  1E46 proc)      zero raw 0BC0 there, both          (0A99) or middle-path        else fall into body -> lcall
                  scanned+asserted)                 scratch (0839); roll then   103B:27C9 position call.
                                                    ALWAYS (no re-check)
19BF x10        NONE    exactly 0 (hook-counted      cue call sites 152B/154F/   arg [BP+6] -> conditional
  (017D:19BF)     (proc bytes: 2 far calls          1561/1579/1591/1678/19FF/    lcall 17C5:0002 iff [0x15C]!=0;
                  only: 2FDC + 17C5:0002;           1A14/1C7A/1CA3 (spelling    no dice on either branch.
                  no 0BC0/19DD/19F3)                count asserted == 10)
--------------------------------------------------------------------------------
NOT covered here (out of scope per brief): presentation/sound semantics beyond
the zero-dice proof, kills, wrap-up (0728 x4 + 0FAE x1). docs/ untouched.

Layout (CS=0 everywhere)
------------------------
Code page [0,64K): slices at true offsets + 017D procs (19DD/19F3/2FDC) with
187F->0 patch (counts asserted) + RNG @0x0BC0 (ES imm -> 0x3858) + 19BF @0x19BF
(187F->0 patched, 17C5 left verbatim -> stub region) + retf-stub for 17C5:0002
at spelled linear 0x17C52. Max used offset 0x2FEE. No overlaps.
Data: one region [0x2A000,0x3E000): DS=0x2A0F crafted pools; ES=0x3858 image
tables + RNG state [0x4FC0] + [0x3103]. Records crafted per run (runtime-only,
image holds pointers there -- never read by these slices).

Usage:
    /mnt/data/venv-bt/bin/python tools/unicorn/draw_bench.py
Exit 0 = all checks pass (selftest-style asserts; no EXE env override, same as
the sibling benches -- EXE comes from rng_bench).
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
from tables_bench import (
    replica_2d6, replica_cluster, TablesEmu, ENTRY_H, STOP_H,
    ENTRY_C, STOP_C, SEGS_ALL, HIT, ds, es,
)

IMG = open(EXE, "rb").read()

# --- anchors (derived + cross-checked, then asserted) -------------------------
H_FILE = 0x16BBF            # tables_bench: 1465:093F in the image (asserted)
BASE = H_FILE - 0x093F      # = 0x16280
assert BASE == 0x16280, "base drift -- re-derive"
assert IMG[BASE + 0x0297:BASE + 0x0297 + 4] == bytes.fromhex("8b46a4d1"), \
    "TN-head cross-anchor failed (tn_bench 0297)"

D07_ENTRY, D07_STOPS = 0x07D9, {0x07E3, 0x084B}
D07_FILE = BASE + D07_ENTRY
DK_ENTRY, DK_STOPS = 0x0990, {0x09F1}
DK_FILE, DK_LEN = BASE + DK_ENTRY, 0x09F1 - 0x0990
DG_ENTRY, DG_STOPS = 0x0A12, {0x0A1A, 0x0A42}
DG_FILE, DG_LEN = BASE + DG_ENTRY, 0x08
DC_ENTRY, DC_STOPS = 0x0A1A, {0x0A42}
DC_FILE, DC_LEN = BASE + DC_ENTRY, 0x0A42 - 0x0A1A
DT_ENTRY, DT_MISS, DT_HIT = 0x0A42, 0x0A4F, 0x0B23
DT_STOPS = {DT_MISS, DT_HIT}
DT_FILE, DT_LEN = BASE + DT_ENTRY, 0x11
D1E_ENTRY, D1E_TAKE, D1E_SKIP = 0x1E46, 0x1E64, 0x1EAF
D1E_FILE, D1E_LEN = BASE + D1E_ENTRY, 0x1EAF - 0x1E46 + 1
DQ_ENTRY, DQ_STOP = 0x19BF, 0x19DC
DQ_FILE, DQ_LEN = 0x4DBF, 0x1E
STUB_LINEAR = 0x17C5 * 16 + 0x0002   # spelled lcall 17C5:0002 target

DS_VAL = 0x2A0F
ES_TAB = 0x3858
STACK_SEG = 0x4800
STACK_SP = 0x1000
STATE_LINEAR = ES_TAB * 16 + 0x4FC0


def count_raw(before, after, cap=300):
    """Raw 0BC0 draws between two 3-byte states (replica-stepped)."""
    cur, n = tuple(before), 0
    while tuple(cur) != tuple(after) and n < cap:
        cur = replica_next(cur)[1]
        n += 1
    assert tuple(cur) == tuple(after), "state unreachable %r -> %r" % (
        before, after)
    return n


class DrawEmu:
    """Slices D07/DK/DG/DC/DT/D1E/DQ + dice-invocation + stub-hit counters."""

    def __init__(self):
        self.uc = Uc(UC_ARCH_X86, UC_MODE_16)
        self.uc.mem_map(0, 0x10000)
        self.uc.mem_map(0x2A000, 0x14000)
        self.uc.mem_map(0x17000, 0x1000)   # 17C5:0002 stub at spelled linear
        self.uc.mem_map(0x48000, 0x2000)   # stack headroom above SP

        def put(off, file, ln, head, nlcall187f):
            sl = bytearray(IMG[file:file + ln])
            assert len(sl) == ln and bytes(sl[:len(head)]) == head, \
                "slice %04x head changed -- re-derive" % off
            assert sl.count(0x9A) == nlcall187f + \
                sum(1 for i in range(len(sl) - 4)
                    if sl[i] == 0x9A and struct.unpack(
                        "<H", sl[i + 3:i + 5])[0] != 0x187F), \
                "slice %04x far-call count changed" % off
            n = 0
            for i in range(len(sl) - 4):
                if sl[i] == 0x9A and sl[i + 3] == 0x7F \
                        and sl[i + 4] == 0x18:
                    sl[i + 3:i + 5] = struct.pack("<H", 0)
                    n += 1
            assert n == nlcall187f, "slice %04x 187F-patch count %d" % (
                off, n)
            self.uc.mem_write(off, bytes(sl))
            return bytes(sl)

        put(D07_ENTRY, D07_FILE, 0x0A,
            bytes.fromhex("9add1900003b46d07d68"), 0)
        dk = put(DK_ENTRY, DK_FILE, DK_LEN,
                 bytes.fromhex("837eb820755b"), 1)
        assert dk.count(0x9A) == 1, "K-slice far calls changed"
        put(DG_ENTRY, DG_FILE, DG_LEN,
            bytes.fromhex("2680bce42e017628"), 0)
        dcc = put(DC_ENTRY, DC_FILE, DC_LEN,
                  bytes.fromhex("9add190000"), 0)
        assert dcc[-3:] == bytes.fromhex("894684"), \
            "cluster tail anchor changed"
        dt = put(DT_ENTRY, DT_FILE, DT_LEN,
                 bytes.fromhex("9add1900003b46d0"), 0)
        assert dt[8:10] == bytes.fromhex("7c03") and dt[10:13] == \
            bytes.fromhex("e9d400") and dt[13:16] == bytes.fromhex("b8de3e"), \
            "to-hit branch/msg changed"
        d1e = put(D1E_ENTRY, D1E_FILE, D1E_LEN,
                  bytes.fromhex("558becb806009adc2f7f18"), 1)
        assert d1e[0xC:0x11] == bytes.fromhex("9add190000"), \
            "tail 19DD call moved"
        assert d1e[0x11:0x14] == bytes.fromhex("8946fe"), \
            "tail [BP-2] store moved"
        assert d1e[0x14:0x1E] == bytes.fromhex("3d05007c053d09007e4b"), \
            "tail [5,9] range branch changed"
        dq = put(DQ_ENTRY, DQ_FILE, DQ_LEN,
                 bytes.fromhex("558bec33c0"), 1)
        assert dq == bytes.fromhex(
            "558bec33c09adc2f0000833e5c0100740bff76069a0200c51783c4025dcb"), \
            "19BF body changed -- re-derive zero-dice proof"
        # 017D procs at true offsets (same as tables_bench).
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
        n = 0
        for code in (dd, d1):
            code = bytearray(code)
            for i in range(len(code) - 4):
                if code[i] == 0x9A and code[i + 3] == 0x7F \
                        and code[i + 4] == 0x18:
                    code[i + 3:i + 5] = struct.pack("<H", 0)
                    n += 1
            self.uc.mem_write(0x19DD if code[0] == 0x33 else 0x19F3,
                              bytes(code))
        assert n == 3, "017D 187F-patch count changed"
        self.uc.mem_write(0x2FDC, a2)
        self.uc.mem_write(0x0BC0, load_function())
        # Image tables (same as tables_bench).
        self.uc.mem_write(es(0x2D11), IMG[0x3A1B0 + 0x2D11:
                                           0x3A1B0 + 0x2D11 + 32])
        self.uc.mem_write(es(0x2E40), IMG[0x3A1B0 + 0x2E40:
                                           0x3A1B0 + 0x2E40 + 64])
        self.uc.mem_write(es(0x2E5E), IMG[0x3A1B0 + 0x2E5E:
                                           0x3A1B0 + 0x2E5E + 93])
        # 17C5:0002 stub: bare retf (balances the cue's far call).
        self.uc.mem_write(STUB_LINEAR, b"\xCB")
        self.dice = {0x0BC0: 0, 0x19DD: 0, 0x19F3: 0}
        self.stub_hits = 0
        self._stop_at = set()
        self._hit = None
        self.uc.hook_add(UC_HOOK_CODE, self._hook)

    def _hook(self, uc, address, _size, _user):
        if address in self.dice:
            self.dice[address] += 1
        if address == STUB_LINEAR:
            self.stub_hits += 1
        if address in self._stop_at:
            self._hit = address
            uc.emu_stop()

    def _base_setup(self, state):
        uc = self.uc
        bp = STACK_SEG * 16 + STACK_SP - 4
        uc.mem_write(bp - 128, bytes(128))
        uc.mem_write(STATE_LINEAR, bytes(state))
        sstop = STACK_SEG * 16 + STACK_SP
        uc.mem_write(sstop - 4, b"\x00\x00")
        uc.mem_write(sstop - 2, b"\x00\x00")
        return bp, sstop

    def _regs(self, bp, es_val=0, bx=0x1234, si=0xDEF0):
        for reg, val in ((UC_X86_REG_SS, STACK_SEG),
                         (UC_X86_REG_SP, STACK_SP - 4),
                         (UC_X86_REG_BP, bp - STACK_SEG * 16),
                         (UC_X86_REG_DS, DS_VAL),
                         (UC_X86_REG_ES, es_val),
                         (UC_X86_REG_CS, 0),
                         (UC_X86_REG_BX, bx),
                         (UC_X86_REG_CX, 0x5678),
                         (UC_X86_REG_DX, 0x9ABC),
                         (UC_X86_REG_SI, si),
                         (UC_X86_REG_DI, 0x1357)):
            self.uc.reg_write(reg, val)

    def _go(self, entry, stops):
        self.dice = {0x0BC0: 0, 0x19DD: 0, 0x19F3: 0}
        self.stub_hits = 0
        self._stop_at = set(stops)
        self._hit = None
        try:
            self.uc.emu_start(entry, 0, count=20000)
        except Exception as exc:  # noqa: BLE001
            return "unicorn fault: %s" % exc
        if self._hit not in stops:
            return "stop not reached (EIP=%04x)" % \
                self.uc.reg_read(UC_X86_REG_EIP)
        return None

    def run_flat(self, entry, stops, frame, segwords, writes, state,
                 es_val=0, bx=0x1234, si=0xDEF0):
        """Flat slice (no own frame): 07DE/K-gate/DG/DC/DT."""
        uc = self.uc
        bp, _sstop = self._base_setup(state)
        for off, val in frame.items():
            uc.mem_write(bp - off, struct.pack("<H", val))
        for off, val in segwords.items():
            uc.mem_write(ds(off), struct.pack("<H", val))
        for addr, data in writes:
            uc.mem_write(addr, data)
        self._regs(bp, es_val, bx, si)
        err = self._go(entry, stops)
        if err:
            return None, None, None, None, err
        if uc.reg_read(UC_X86_REG_SP) != STACK_SP - 4:
            return None, None, None, None, "stack unbalanced (SP=%04x)" % \
                uc.reg_read(UC_X86_REG_SP)
        out = {}
        for off in (0x30, 0x48, 0x60, 0x7C):
            out[off] = struct.unpack("<H", uc.mem_read(bp - off, 2))[0]
        after = tuple(uc.mem_read(STATE_LINEAR, 3))
        return uc.reg_read(UC_X86_REG_AX) & 0xFFFF, out, after, \
            dict(self.dice), None

    def run_proc(self, entry, stops, pushes, dswrites, state, cueid=None):
        """Near/far proc with own BP frame (1E46-near, 19BF-far)."""
        uc = self.uc
        _bp, sstop = self._base_setup(state)
        for off, val in dswrites.items():
            uc.mem_write(ds(off), struct.pack("<H", val & 0xFF))
        sp = sstop
        if entry == D1E_ENTRY:      # near call: args + fake ret IP
            for w in pushes:
                sp -= 2
                uc.mem_write(sp, struct.pack("<H", w))
            sp -= 2
            uc.mem_write(sp, b"\x00\x00")
        else:                      # far call: fake IP+CS, arg below them
            uc.mem_write(sp + 2, struct.pack("<H", cueid))
            sp -= 4
            uc.mem_write(sp, b"\x00\x00\x65\x14")
        for reg, val in ((UC_X86_REG_SS, STACK_SEG),
                         (UC_X86_REG_SP, sp - STACK_SEG * 16),
                         (UC_X86_REG_BP, sp - STACK_SEG * 16),
                         (UC_X86_REG_DS, DS_VAL),
                         (UC_X86_REG_ES, 0),
                         (UC_X86_REG_CS, 0),
                         (UC_X86_REG_BX, 0x1234),
                         (UC_X86_REG_CX, 0x5678),
                         (UC_X86_REG_DX, 0x9ABC),
                         (UC_X86_REG_SI, 0xDEF0),
                         (UC_X86_REG_DI, 0x1357)):
            uc.reg_write(reg, val)
        err = self._go(entry, stops)
        if err:
            return None, None, None, None, err
        bpnow = STACK_SEG * 16 + uc.reg_read(UC_X86_REG_BP)
        ax = uc.reg_read(UC_X86_REG_AX) & 0xFFFF
        slot = struct.unpack("<H", uc.mem_read(bpnow - 2, 2))[0]
        after = tuple(uc.mem_read(STATE_LINEAR, 3))
        ok5330 = uc.mem_read(ds(0x5330), 2) == b"\x00\x00"
        return ax, slot, after, dict(self.dice), \
            None if ok5330 else "2FDC failure path taken"


SEGS_K = {0x563C: DS_VAL, 0x5666: DS_VAL, 0x5668: ES_TAB,
          0x5648: DS_VAL, 0x5652: ES_TAB, 0x566A: ES_TAB, 0x566C: ES_TAB}
SEGS_DC = {0x5652: ES_TAB, 0x566C: ES_TAB}

SEED_A, SEED_B = (0x04, 0x03, 0x02), (0x91, 0xB8, 0x9B)


def main():
    emu = DrawEmu()
    failures = 0
    maxraw = {}

    def check(name, cond, detail=""):
        nonlocal failures
        if not cond:
            print("FAIL %s %s" % (name, detail))
            failures += 1

    def raw_sweep(name, entry_kind, runs):
        """Max raw draws over crafted runs (executed, per site)."""
        mx = 0
        for before, after in runs:
            mx = max(mx, count_raw(before, after))
        maxraw[name] = mx

    # -- D07: TN confirm (reads [BP-48], never writes) -------------------------
    d07runs = []
    for seed in (SEED_A, SEED_B):
        s = seed
        fixed, s = replica_2d6(s)
        for tn, want_stop in ((fixed - 1, 0x084B), (fixed, 0x084B),
                              (fixed + 1, 0x07E3)):
            ax, out, after, dice, err = emu.run_flat(
                D07_ENTRY, D07_STOPS, {0x30: tn}, {}, [], seed)
            stop = emu._hit
            check("D07 seed=%s tn=%d" % (bytes(seed).hex(), tn),
                  err is None and stop == want_stop and out[0x30] == tn
                  and ax == fixed,
                  "stop=%s ax=%s tn=%s err=%s" % (stop, ax, out, err))
            if err is None:
                d07runs.append((seed, after))
                n = count_raw(seed, after)
                want_min = 2 if tn != fixed + 1 else 2
                check("D07 draws seed=%s tn=%d" % (bytes(seed).hex(), tn),
                      dice[0x19DD] == 1 and dice[0x0BC0] == n and n >= 2,
                      "dice=%s raw=%d" % (dice, n))
    raw_sweep("07DE", None, d07runs)

    # -- DK: kick gate + single raw draw --------------------------------------
    for seed in (SEED_A, SEED_B):
        for weapon, slot, linkbyte, draw in ((0x20, 3, 0x15, True),
                                             (0x20, 7, 0x1B, True),
                                             (0x10, 0, 0x15, False)):
            addr = 0x7D * slot + (0xC734 if slot < 4 else 0xC34C)
            writes = [(ds(addr), bytes([linkbyte])),
                      (es(0x3103), b"\xFE\xCA")]
            ax, out, after, dice, err = emu.run_flat(
                DK_ENTRY, DK_STOPS,
                {0x48: weapon, 0x02: slot, 0x60: 0xCAFE, 0x7C: 0xCAFE},
                SEGS_K, writes, seed)
            if draw:
                b, want_after = replica_next(seed)
                check("DK kick seed=%s slot=%d" % (bytes(seed).hex(), slot),
                      err is None and after == want_after
                      and dice[0x0BC0] == 1 and out[0x60] == HIT[(b & 8) + 3],
                      "after=%s dice=%s out60=%s" % (after, dice, out))
            else:
                check("DK gate seed=%s" % bytes(seed).hex(),
                      err is None and after == seed and dice[0x0BC0] == 0
                      and dice[0x19DD] == 0 and out[0x60] == 0xCAFE,
                      "leak: %s %s %s" % (after, dice, out))

    # -- DG: cluster gate ------------------------------------------------------
    for seed in (SEED_A, SEED_B):
        for idx, flag, want_stop in ((2, 1, 0x0A42), (3, 2, 0x0A1A),
                                     (4, 8, 0x0A1A)):
            si = idx * 0x11
            writes = [(es(si + 0x2EE3), bytes([5, flag]))]
            ax, out, after, dice, err = emu.run_flat(
                DG_ENTRY, DG_STOPS, {}, {}, writes, seed, es_val=ES_TAB,
                si=si)
            check("DG idx=%d flag=%d" % (idx, flag),
                  err is None and emu._hit == want_stop and after == seed
                  and dice[0x0BC0] == 0,
                  "hit=%s after=%s err=%s" % (emu._hit, after, err))

    # -- DC: cluster 2D6 --------------------------------------------------------
    dcruns = []
    for seed in (SEED_A, SEED_B):
        for idx, flag in ((2, 2), (3, 3), (5, 5), (7, 7), (8, 8)):
            dmg = 5
            si = idx * 0x11
            writes = [(es(si + 0x2EE3), bytes([dmg, flag]))]
            ax, out, after, dice, err = emu.run_flat(
                DC_ENTRY, DC_STOPS, {0x7C: dmg}, SEGS_DC, writes, seed,
                si=si, bx=0x1234)
            want, want_state, drew = replica_cluster(dmg, flag, seed)
            check("DC seed=%s idx=%d flag=%d" % (bytes(seed).hex(), idx,
                                                flag),
                  err is None and out[0x7C] == want and after == want_state
                  and dice[0x19DD] == 1,
                  "emu=(%s,%s) port=(%s,%s) %s" % (out.get(0x7C), after,
                                                  want, want_state, err))
            if err is None:
                dcruns.append((seed, after))
    raw_sweep("0A1A", None, dcruns)

    # -- DT: to-hit gate ---------------------------------------------------------
    dtruns = []
    for seed in (SEED_A, SEED_B):
        s = seed
        fixed, s = replica_2d6(s)
        for tn, want_stop in ((fixed - 1, DT_HIT), (fixed, DT_HIT),
                              (fixed + 1, DT_MISS)):
            ax, out, after, dice, err = emu.run_flat(
                DT_ENTRY, DT_STOPS, {0x30: tn}, {}, [], seed)
            check("DT seed=%s tn=%d" % (bytes(seed).hex(), tn),
                  err is None and emu._hit == want_stop and ax == fixed
                  and out[0x30] == tn,
                  "hit=%s ax=%s err=%s" % (emu._hit, ax, err))
            if err is None:
                dtruns.append((seed, after))
    raw_sweep("0A42", None, dtruns)

    # -- D1E: tail proc ------------------------------------------------------------
    d1eruns, saw_take, saw_skip = [], False, False
    for seed in (SEED_A, SEED_B):
        for bxv, a8, a10 in ((0x0100, 0xFFFF, 0x0000),
                             (0x0200, 0x0000, 0xFFFF)):
            ax, slot, after, dice, err = emu.run_proc(
                D1E_ENTRY, {D1E_TAKE, D1E_SKIP}, [0xFFFF, a8, bxv, 0x1465],
                {}, seed)
            if err:
                check("D1E seed=%s" % bytes(seed).hex(), False, err)
                continue
            check("D1E draws/regs seed=%s" % bytes(seed).hex(),
                  dice[0x19DD] == 1 and dice[0x0BC0] == count_raw(seed, after)
                  and slot == ax,
                  "dice=%s slot=%s ax=%s" % (dice, slot, ax))
            if 5 <= ax <= 9:
                saw_skip = True
                check("D1E skip seed=%s roll=%d" % (bytes(seed).hex(), ax),
                      emu._hit == D1E_SKIP, "hit=%s" % emu._hit)
            else:
                saw_take = True
                check("D1E take seed=%s roll=%d" % (bytes(seed).hex(), ax),
                      emu._hit == D1E_TAKE, "hit=%s" % emu._hit)
            d1eruns.append((seed, after))
    for i in range(60):
        seed = ((i * 37 + 11) & 0xFF, (i * 91 + 5) & 0xFF,
                (i * 53 + 29) & 0xFF)
        ax, slot, after, dice, err = emu.run_proc(
            D1E_ENTRY, {D1E_TAKE, D1E_SKIP}, [0, 0xFFFF, 0x0100, 0x1465],
            {}, seed)
        if err:
            check("D1E sweep %d" % i, False, err)
            continue
        check("D1E sweep %d roll=%s" % (i, ax),
              (emu._hit == D1E_SKIP) == (5 <= ax <= 9), "hit=%s" % emu._hit)
        if 5 <= ax <= 9:
            saw_skip = True
        else:
            saw_take = True
    check("D1E both stops observed", saw_take and saw_skip,
          "take=%s skip=%s" % (saw_take, saw_skip))
    raw_sweep("1E52", None, d1eruns)

    # -- DQ: cue zero-dice ------------------------------------------------------------
    for seed in (SEED_A, SEED_B):
        for present, cue in ((0, 0), (1, 1), (1, 7)):
            ax, slot, after, dice, err = emu.run_proc(
                DQ_ENTRY, {DQ_STOP}, [], {0x15C: present}, seed, cueid=cue)
            check("DQ seed=%s live=%d cue=%d" % (bytes(seed).hex(), present,
                                                cue),
                  err is None and after == seed and dice[0x0BC0] == 0
                  and dice[0x19DD] == 0 and dice[0x19F3] == 0
                  and emu.stub_hits == (1 if present else 0),
                  "after=%s dice=%s stub=%d err=%s" % (after, dice,
                                                      emu.stub_hits, err))

    # -- TN slice draws 0 (re-proof; slice A builds, never rolls) ---------------
    from tn_bench import TnEmu, SEGS, base_writes
    temu = TnEmu()
    for w in (base_writes(terrain=3, slot=0),
              base_writes(terrain=3, slot=0, weapon=0x20)):
        tn, after, err = temu.run_tn({0x5C: 2, 0x48: 0x10, 0x02: 0, 0x78: 5},
                                     SEGS, w, SEED_A)
        check("TN draws=0", err is None and tuple(after) == SEED_A,
              "after=%s err=%s" % (after, err))

    # -- max raw draws per 2D6 site (executed sweep, 200 seeds) ----------------
    for name, entry, stops, mkframe in (
            ("07DE", D07_ENTRY, D07_STOPS, lambda: ({0x30: 7}, {}, [])),
            ("0A42", DT_ENTRY, DT_STOPS, lambda: ({0x30: 7}, {}, []))):
        mx = maxraw.get(name, 0)
        for i in range(200):
            seed = ((i * 37 + 11) & 0xFF, (i * 91 + 5) & 0xFF,
                    (i * 53 + 29) & 0xFF)
            frame, segw, writes = mkframe()
            ax, out, after, dice, err = emu.run_flat(
                entry, stops, frame, segw, writes, seed)
            if err is None:
                mx = max(mx, count_raw(seed, after))
        maxraw[name] = mx
    for i in range(200):
        seed = ((i * 37 + 11) & 0xFF, (i * 91 + 5) & 0xFF,
                (i * 53 + 29) & 0xFF)
        idx, flag = 3, 2 + (i % 7)
        si = idx * 0x11
        ax, out, after, dice, err = emu.run_flat(
            DC_ENTRY, DC_STOPS, {0x7C: 5}, SEGS_DC,
            [(es(si + 0x2EE3), bytes([5, flag]))], seed, si=si)
        if err is None:
            maxraw["0A1A"] = max(maxraw.get("0A1A", 0),
                                 count_raw(seed, after))
    for i in range(200):
        seed = ((i * 57 + 3) & 0xFF, (i * 29 + 77) & 0xFF,
                (i * 71 + 41) & 0xFF)
        ax, slot, after, dice, err = emu.run_proc(
            D1E_ENTRY, {D1E_TAKE, D1E_SKIP}, [0, 0xFFFF, 0x0100, 0x1465],
            {}, seed)
        if err is None:
            maxraw["1E52"] = max(maxraw.get("1E52", 0),
                                 count_raw(seed, after))

    # -- perturbation: one input bit flips a predicted draw-count change ------
    si = 3 * 0x11
    ax, out, after, dice, err = emu.run_flat(
        DG_ENTRY, DG_STOPS, {}, {},
        [(es(si + 0x2EE3), bytes([5, 0x02]))], SEED_A, es_val=ES_TAB, si=si)
    hit_on = emu._hit
    ax, out, after, dice, err = emu.run_flat(
        DG_ENTRY, DG_STOPS, {}, {},
        [(es(si + 0x2EE3), bytes([5, 0x00]))], SEED_A, es_val=ES_TAB, si=si)
    check("perturb flag bit1 0x02->0x00",
          hit_on == 0x0A1A and emu._hit == 0x0A42
          and dice[0x0BC0] == 0 and after == SEED_A,
          "on=%s off=%s" % (hit_on, emu._hit))
    ax, out, after, dice, err = emu.run_flat(
        DK_ENTRY, DK_STOPS,
        {0x48: 0x20, 0x02: 3, 0x60: 0xCAFE, 0x7C: 0xCAFE}, SEGS_K,
        [(ds(0x7D * 3 + 0xC734), bytes([0x15])),
         (es(0x3103), b"\xFE\xCA")], SEED_A)
    b, want_after = replica_next(SEED_A)
    check("perturb weapon bit5 0x20 (predict +1 raw)",
          after == want_after and dice[0x0BC0] == 1,
          "after=%s dice=%s" % (after, dice))
    ax, out, after, dice, err = emu.run_flat(
        DK_ENTRY, DK_STOPS,
        {0x48: 0x00, 0x02: 3, 0x60: 0xCAFE, 0x7C: 0xCAFE}, SEGS_K,
        [(ds(0x7D * 3 + 0xC734), bytes([0x15])),
         (es(0x3103), b"\xFE\xCA")], SEED_A)
    check("perturb weapon bit5 0x00 (predict +0 raw)",
          after == SEED_A and dice[0x0BC0] == 0,
          "after=%s dice=%s" % (after, dice))

    # -- end-to-end cross-checks (executed slices chained, gate-consistent) ---
    hemu = TablesEmu()
    s0 = (160, 132, 26)   # live_ml_hit_torso_full: solo ML hit
    ax, out, mem, s1, err = hemu.run(
        ENTRY_H, STOP_H, {0x60: 0x11}, SEGS_ALL,
        [(ds(0x396C), bytes([0x15])), (ds(0x45B6), bytes([0x15]))], s0, 0)
    check("X1 hitloc", err is None, err)
    ax, out, s2, dice, err = emu.run_flat(DT_ENTRY, DT_STOPS, {0x30: 2},
                                          {}, [], s1)
    check("X1 live_ml_hit_torso_full 0971+0A42 -> a0841a->6a41a0",
          err is None and emu._hit == DT_HIT and tuple(s2) == (106, 65, 160),
          "s2=%s hit=%s err=%s" % (s2, emu._hit, err))

    s0 = (77, 160, 173)   # live_double_hit_r4: ML hit + SRM2 1-hit
    ax, out, mem, s1, err = hemu.run(
        ENTRY_H, STOP_H, {0x60: 0x11}, SEGS_ALL,
        [(ds(0x396C), bytes([0x15])), (ds(0x45B6), bytes([0x15]))], s0, 0)
    check("X2a hitloc ML", err is None, err)
    ax, out, s2, dice, err = emu.run_flat(DT_ENTRY, DT_STOPS, {0x30: 2},
                                          {}, [], s1)
    check("X2b tohit ML", err is None and emu._hit == DT_HIT, err)
    ax, out, mem, s3, err = hemu.run(
        ENTRY_H, STOP_H, {0x60: 0x11}, SEGS_ALL,
        [(ds(0x396C), bytes([0x15])), (ds(0x45B6), bytes([0x15]))], s2, 0)
    check("X2c hitloc SRM2", err is None, err)
    ax, out, mem, s4, err = hemu.run(
        ENTRY_C, STOP_C, {0x48: 2, 0x7C: 0xCAFE}, SEGS_ALL,
        [(es(2 * 0x11 + 0x2EE3), bytes([2, 2]))], s3, 0x1234,
        si_want=2 * 0x11)
    check("X2d cluster flag2", err is None, err)
    ax, out, s5, dice, err = emu.run_flat(DT_ENTRY, DT_STOPS, {0x30: 2},
                                          {}, [], s4)
    check("X2 live_double_hit_r4 5x2D6 -> 4da0ad->07644b",
          err is None and emu._hit == DT_HIT and tuple(s5) == (7, 100, 75),
          "s5=%s hit=%s err=%s" % (s5, emu._hit, err))
    # cluster-skip in chain: flag 1 draws 0
    ax, out, mem, s6, err = hemu.run(
        ENTRY_C, STOP_C, {0x48: 1, 0x7C: 0xCAFE}, SEGS_ALL,
        [(es(1 * 0x11 + 0x2EE3), bytes([5, 1]))], s5, 0x1234,
        si_want=1 * 0x11)
    check("X2f cluster flag1 draws 0", err is None and tuple(s6) == s5,
          "s6=%s err=%s" % (s6, err))

    print("max raw draws per 2D6 site (executed, 200-seed sweep + proofs): "
          + ", ".join("%s=%d" % kv for kv in sorted(maxraw.items())))
    print("PASS" if failures == 0 else "FAILURES=%d" % failures)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
