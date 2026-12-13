#!/usr/bin/env python3
"""Unicorn testbench v1: combat TARGET NUMBER (TN) computation + to-hit gates.

Slice A (TN build): 1465:0297 -> 1465:0428. Shipped bytes at file 0x16517,
len 0x191 (base 0x16280 + linear; anchor: tables_bench 1465:093F @ 0x16BBF).
  0297 mov AX,[BP-92] / shl 1 / +4 -> [BP-48]        (base action*2+4)
  02A2 weapon==0x20 -> TN=3 + 0FAE:1B44(0x24,slot)   (kick popcounts)
                  + 0FAE:1B44(0x25,slot)
  02E0 terrain: BX=0x30*slot; AL=[BX+0x32C6] seg[0x5654]; cbw; +1; TN+=AX
  02F6 skill:   SI=[BP-40]; AL=[BP+SI-120]; ES=[0x5656]; AL=[BX+0x2D1A];
                cbw; TN+=AX                            (NO clamp in binary)
  0336 party (slot<4):  story [SI-14437]!=0 -> TN+=2   (SI=0x7D*slot;
                -14437 == +0xC79B); heat [BX+0x6E] seg[0x5650]:
                >=8/0xD/0x11/0x18 -> +1 each (FOUR threshold INCs)
  03AF enemy (12<=slot<16): story [SI-15437]!=0 -> +2  (== +0xC3B3);
                heat [BX+0x66]: same four INCs
  slots 4..11: NO story/heat addends. 0428 mov ES,[0x565A] = first
  post-TN insn (stop AT it, never executed).
  NOTE the separate >>3 term lives LATER (1465:0924, [BX+0x32AE]>>3,
  091D-path only) — NOT in this slice. C's `heat>>3` conflates the two.
Slice B (to-hit roll): 1465:0A42 (file 0x16CC2): call 19DD; cmp AX,[BP-48];
  jl 0A4F(miss msg 0x3EDE) else jmp 0B23. Stops {0x0A4F, 0x0B23}.
Slice C (07DE gate): 1465:07D9 (file 0x16A59): call 19DD; cmp AX,[BP-48];
  jge 084B else fall to 07E3. Stops {0x07E3, 0x084B}. Same rule, other site.

Callees (all shipped bytes, verbatim, zero patches):
  0FAE:1B44 file 0x13254 len 0x4B, mapped @0xFE54 (=0x0E31*16+0x1B44, the
    link-seg:offset the slice's `9A 44 1B 31 0E` calls resolve to).
  19FC:2FDC file 0x1EBCC 13B @0x2FDC and @0x1B7CC (=0x187F*16+0x2FDC).
  017D:19DD file 0x4DDD 0x16B / 017D:19F3 file 0x4DF3 0x20B @true offsets
    (their three `9A..7F18` inner calls land on the 0x1B7CC copy).
  19FC:0BC0 via rng_bench.load_function() @0x0BC0.
Data: one region [0x2A000,0x40000). DS=0x2A0F crafted (story/map/heat/
  kick/accumulator pools); ES=0x3858 image bytes for the skill table
  (file 0x3CECA = 0x3A1B0+0x2D1A; first 13 pinned vs combat.c, rest recorded).
  Skill table is STATIC image data (combat.c's "runtime table" comment is
  stale for the table itself; only the SEGMENT is runtime-selected).

Usage:
    /mnt/data/venv-bt/bin/python tools/unicorn/tn_bench.py
Exit 0 = harness green (selftest pin + corpus written). Mismatches vs the C
formula print as D2 items; they do NOT fail the run (surfacing is the job).
"""
import hashlib
import json
import os
import struct
import subprocess
import sys

from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UC_HOOK_CODE
from unicorn.x86_const import (
    UC_X86_REG_AX, UC_X86_REG_BX, UC_X86_REG_CX, UC_X86_REG_DX,
    UC_X86_REG_SI, UC_X86_REG_DI, UC_X86_REG_SP, UC_X86_REG_BP,
    UC_X86_REG_SS, UC_X86_REG_DS, UC_X86_REG_ES, UC_X86_REG_CS,
    UC_X86_REG_EIP,
)

from rng_bench import EXE, load_function, replica_next

HERE = os.path.dirname(os.path.abspath(__file__))
CORPUS = os.path.normpath(os.path.join(HERE, "..", "playtest", "corpus",
                                       "tn_sweep_v1.json"))
CBIN = os.path.normpath(os.path.join(HERE, "..", "..", "btech-c", "build",
                                     "btech-c"))

IMG = open(EXE, "rb").read()
SHA = hashlib.sha256(IMG).hexdigest()

# --- image anchors ----------------------------------------------------------
TN_BASE = 0x16280            # file = TN_BASE + linear (from 093F @ 0x16BBF)
TN_ENTRY, TN_STOP = 0x0297, 0x0428
TN_FILE = TN_BASE + TN_ENTRY          # 0x16517
TN_LEN = TN_STOP - TN_ENTRY           # 0x191
I144_FILE, I144_LEN = 0x13254, 0x4B   # 0FAE:1B44
I144_MAP = 0x0E31 * 16 + 0x1B44       # 0xFE54
F2DC_FILE = 0x1EBCC
F2DC_MAP2 = 0x187F * 16 + 0x2FDC      # 0x1B7CC
D19DD_FILE, D19DD_LEN = 0x4DDD, 0x16
D19F3_FILE, D19F3_LEN = 0x4DF3, 0x20
TO_A, TO_A_MISS, TO_A_HIT = 0x0A42, 0x0A4F, 0x0B23
TO_A_FILE = TN_BASE + TO_A            # 0x16CC2
TO_C, TO_C_LT, TO_C_GE = 0x07D9, 0x07E3, 0x084B
TO_C_FILE = TN_BASE + TO_C            # 0x16A59
SKILL_FILE = 0x3A1B0 + 0x2D1A         # 0x3CECA
SKILL_IMG = IMG[SKILL_FILE:SKILL_FILE + 32]
C_SKILL13 = [0, 0, 0, 1, 1, 2, 2, 3, 3, 3, 4, 4, 4]
assert list(SKILL_IMG[:13]) == C_SKILL13, "skill image head changed"

DS_VAL, ES_SKILL = 0x2A0F, 0x3858
STACK_SEG, STACK_SP = 0x4800, 0x1000
STATE_LINEAR = ES_SKILL * 16 + 0x4FC0


def ds(off):
    return DS_VAL * 16 + off


def es(off):
    return ES_SKILL * 16 + off


def replica_die(state):
    while True:
        b, state = replica_next(state)
        v = b & 7
        if v <= 5:
            return v + 1, state


class TnEmu:
    def __init__(self):
        self.uc = Uc(UC_ARCH_X86, UC_MODE_16)
        self.uc.mem_map(0, 0x10000)
        self.uc.mem_map(0x1B000, 0x1000)  # 187F:2FDC linear 0x1B7CC
        self.uc.mem_map(0x19000, 0x1000)  # 187F:0BC0 linear 0x193B0
        self.uc.mem_map(0x2A000, 0x16000)
        self.uc.mem_map(0x48000, 0x2000)  # stack headroom above SP
        sl = bytes(IMG[TN_FILE:TN_FILE + TN_LEN])
        assert len(sl) == TN_LEN and sl[:4] == bytes.fromhex("8b46a4d1"), \
            "TN slice head changed -- re-derive"
        assert sl.count(0x9A) == 2, "TN far-call count changed -- re-derive"
        for i in range(len(sl) - 4):
            if sl[i] == 0x9A:
                assert (sl[i + 1], sl[i + 2], sl[i + 3], sl[i + 4]) == \
                    (0x44, 0x1B, 0x31, 0x0E), "TN call target changed"
        assert bytes(IMG[TN_BASE + TN_STOP:TN_BASE + TN_STOP + 4]) == \
            bytes.fromhex("8e065a56"), "TN stop anchor changed"
        self.uc.mem_write(TN_ENTRY, sl)
        f44 = bytes(IMG[I144_FILE:I144_FILE + I144_LEN])
        assert f44[:6] == bytes.fromhex("558becb80400"), "1B44 head changed"
        assert f44[-4:] == bytes.fromhex("8be55dcb"), "1B44 tail changed"
        assert f44.count(0x9A) == 1 and \
            bytes([f44[f44.index(0x9A) + 3], f44[f44.index(0x9A) + 4]]) == \
            bytes([0x7F, 0x18]), "1B44 inner call changed"
        self.uc.mem_write(I144_MAP, f44)
        dd = bytes(IMG[D19DD_FILE:D19DD_FILE + D19DD_LEN])
        d1 = bytes(IMG[D19F3_FILE:D19F3_FILE + D19F3_LEN])
        assert dd[0] == 0x33 and dd[-1] == 0xCB
        assert d1[0] == 0x55 and d1[-1] == 0xCB
        n187f = 0
        for code in (dd, d1):
            for i in range(len(code) - 4):
                if code[i] == 0x9A and code[i + 3] == 0x7F and \
                        code[i + 4] == 0x18:
                    n187f += 1
        assert n187f == 3, "19DD/19F3 inner-call count changed"
        self.uc.mem_write(0x19DD, dd)
        self.uc.mem_write(0x19F3, d1)
        with open(EXE, "rb") as f:
            f.seek(F2DC_FILE)
            a2 = f.read(0x13)
        assert len(a2) == 0x13 and a2[0] == 0x59 and a2[-1] == 0xCB, \
            "2FDC bounds changed"
        self.uc.mem_write(0x2FDC, a2)
        self.uc.mem_write(F2DC_MAP2, a2)
        rng = load_function()
        self.uc.mem_write(0x0BC0, rng)
        self.uc.mem_write(0x187F * 16 + 0x0BC0, rng)
        # every far call left verbatim must resolve to a mapped copy:
        # 187F:2FDC -> 0x1B7CC, 187F:0BC0 -> 0x193B0, 0E31:1B44 -> 0xFE54.
        for blob, name in ((sl, "TN"), (f44, "1B44"), (dd, "19DD"),
                           (d1, "19F3"), (a2, "2FDC")):
            for i in range(len(blob) - 4):
                if blob[i] == 0x9A:
                    seg = struct.unpack("<H", blob[i + 3:i + 5])[0]
                    off = struct.unpack("<H", blob[i + 1:i + 3])[0]
                    assert (seg, off) in ((0x187F, 0x2FDC), (0x187F, 0x0BC0),
                                          (0x0E31, 0x1B44),
                                          (0x0000, 0x19DD)), \
                        "%s far call %04x:%04x unmapped" % (name, seg, off)
        assert bytes(IMG[TO_A_FILE:TO_A_FILE + 8]) == \
            bytes.fromhex("9add1900003b46d0"), "0A42 head changed"
        assert bytes(IMG[TO_A_FILE + 8:TO_A_FILE + 12]) == \
            bytes.fromhex("7c03e9d4"), "0A42 branch changed"
        assert bytes(IMG[TO_A_FILE + 13:TO_A_FILE + 16]) == \
            bytes.fromhex("b8de3e"), "0A4F miss-msg changed"
        assert bytes(IMG[TO_C_FILE:TO_C_FILE + 8]) == \
            bytes.fromhex("9add1900003b46d0"), "07D9 head changed"
        # to-hit slices (stops fire before executing AT the stop address,
        # but the bytes up to it must be live)
        self.uc.mem_write(0x0A42, bytes(IMG[TO_A_FILE:TO_A_FILE + 16]))
        self.uc.mem_write(0x07D9, bytes(IMG[TO_C_FILE:TO_C_FILE + 11]))
        self.uc.mem_write(es(0x2D1A), bytes(SKILL_IMG))
        self._stop_at = set()
        self._hit = None
        self.uc.hook_add(UC_HOOK_CODE, self._hook)

    def _hook(self, uc, address, _size, _user):
        if address in self._stop_at:
            self._hit = address
            uc.emu_stop()

    def _setup(self, frame, segwords, writes, state):
        uc = self.uc
        bp = STACK_SEG * 16 + STACK_SP - 4
        sp_init = bp - 128
        uc.mem_write(bp - 128, bytes(128))
        for off, val in frame.items():
            uc.mem_write(bp - off, struct.pack("<H", val))
        for off, val in segwords.items():
            uc.mem_write(ds(off), struct.pack("<H", val))
        for addr, data in writes:
            uc.mem_write(addr, data)
        uc.mem_write(STATE_LINEAR, bytes(state))
        sstop = STACK_SEG * 16 + STACK_SP
        uc.mem_write(sstop - 4, b"\x00\x00")
        uc.mem_write(sstop - 2, b"\x00\x00")
        for reg, val in ((UC_X86_REG_SS, STACK_SEG),
                         (UC_X86_REG_SP, sp_init - (STACK_SEG * 16)),
                         (UC_X86_REG_BP, STACK_SP - 4),
                         (UC_X86_REG_DS, DS_VAL),
                         (UC_X86_REG_ES, 0), (UC_X86_REG_CS, 0),
                         (UC_X86_REG_BX, 0x1234),
                         (UC_X86_REG_CX, 0x5678),
                         (UC_X86_REG_DX, 0x9ABC),
                         (UC_X86_REG_SI, 0xDEF0),
                         (UC_X86_REG_DI, 0x1357)):
            uc.reg_write(reg, val)
        return bp, sp_init

    def run_tn(self, frame_extra, segwords, writes, state):
        """Run slice A. Returns (TN, state_after, err)."""
        uc = self.uc
        frame = {0x42: 0x0B, 0x40: 0x0000}   # [BP-66] skip dec; SI=0
        frame.update(frame_extra)
        bp, sp_init = self._setup(frame, segwords, writes, state)
        self._stop_at = {TN_STOP}
        self._hit = None
        try:
            uc.emu_start(TN_ENTRY, 0, count=20000)
        except Exception as exc:  # noqa: BLE001
            return None, None, "unicorn fault: %s" % exc
        if self._hit != TN_STOP:
            return None, None, "stop not reached (EIP=%04x)" % \
                uc.reg_read(UC_X86_REG_EIP)
        if uc.reg_read(UC_X86_REG_SP) != sp_init - STACK_SEG * 16:
            return None, None, "stack unbalanced (SP=%04x)" % \
                uc.reg_read(UC_X86_REG_SP)
        tn = struct.unpack("<H", uc.mem_read(bp - 0x30, 2))[0]
        return tn, tuple(uc.mem_read(STATE_LINEAR, 3)), None

    def run_tohit(self, entry, stops, tn, state):
        """Run slice B/C with preset TN. Returns (hit, roll, after, err)."""
        uc = self.uc
        bp, sp_init = self._setup({0x30: tn}, {}, [], state)
        assert bp is not None
        self._stop_at = set(stops)
        self._hit = None
        try:
            uc.emu_start(entry, 0, count=20000)
        except Exception as exc:  # noqa: BLE001
            return None, None, None, "unicorn fault: %s" % exc
        if self._hit not in stops:
            return None, None, None, "stop not reached (EIP=%04x)" % \
                uc.reg_read(UC_X86_REG_EIP)
        if uc.reg_read(UC_X86_REG_SP) != sp_init - STACK_SEG * 16:
            return None, None, None, "stack unbalanced (SP=%04x)" % \
                uc.reg_read(UC_X86_REG_SP)
        roll = uc.reg_read(UC_X86_REG_AX) & 0xFFFF
        after = tuple(uc.mem_read(STATE_LINEAR, 3))
        miss_addrs = {TO_A_MISS, TO_C_LT}
        return (self._hit not in miss_addrs), roll, after, None


SEGS = {0x5654: DS_VAL, 0x5656: ES_SKILL, 0x5648: DS_VAL, 0x5652: DS_VAL,
        0x5658: DS_VAL, 0x5650: DS_VAL, 0x558E: DS_VAL}

SEED = (4, 3, 2)


def base_writes(terrain=0, heat=0, story=0, kb1=0, kb2=0, slot=0,
                weapon=0x10):
    """Crafted runtime pools. skill table comes from the image (init)."""
    w = [(ds(0x30 * slot + 0x32C6), bytes([terrain & 0xFF]))]
    pool = 0x6E if slot < 4 else (0x66 if slot >= 12 else None)
    if pool is not None:
        w.append((ds(slot + pool), bytes([heat & 0xFF])))
    if slot < 4:
        w.append((ds(0x7D * slot - 14437 & 0xFFFF), bytes([story & 0xFF])))
    elif slot >= 12:
        w.append((ds(0x7D * slot - 15437 & 0xFFFF), bytes([story & 0xFF])))
    w.append((ds((0x7D * slot + 0x24 - 14556) & 0xFFFF),
              bytes([kb1 & 0xFF])))
    w.append((ds((0x7D * slot + 0x25 - 14556) & 0xFFFF),
              bytes([kb2 & 0xFF])))
    for wx in (0x10, 0x20):
        w.append((ds(wx * 0x11 + 0x2EE5), bytes([0x03])))
    return w


def c_tn(action, kick, skill, terrain, heat, story, slot=0, kb1=0,
         kb2=0):
    assert os.path.exists(CBIN), "btech-c binary missing: %s" % CBIN
    flat = ("op=tn action=%d kick=%d skill=%d terrain=%d heat=%d story=%d "
            "slot=%d kb1=%d kb2=%d"
            % (action, kick, skill, terrain, heat, story, slot, kb1, kb2))
    out = subprocess.run([CBIN, "--shot", flat], capture_output=True,
                         text=True, check=True).stdout
    for line in out.splitlines():
        if line.startswith("tn="):
            return int(line[3:])
    raise RuntimeError("no tn= in: %r" % out)


def main():
    emu = TnEmu()
    records = []
    fails = []

    def tn_rec(inputs, frame_extra, writes, slot=0, action=2, weapon=0x10,
               skill=5, terrain=0, heat=0, story=0, kb1=0, kb2=0):
        tn, after, err = emu.run_tn(frame_extra, SEGS, writes, SEED)
        assert err is None, "TN run failed %r %s" % (inputs, err)
        assert tuple(after) == tuple(SEED), \
            "TN slice drew! %r %s" % (inputs, after)
        kick = 1 if weapon == 0x20 else 0
        pred = c_tn(inputs["action"], kick, inputs["skill"],
                    inputs["terrain"], inputs["heat"], inputs["story"],
                    inputs.get("slot", 0), inputs.get("kb1", 0),
                    inputs.get("kb2", 0))
        rec = {"kind": "tn", "site": "1465:0297",
               "site_file": "0x%x" % TN_FILE, "inputs": inputs, "tn": tn,
               "c_tn": pred, "agree": tn == pred,
               "rng_before": list(SEED), "rng_after": list(after), "draws": 0}
        records.append(rec)
        if tn != pred:
            fails.append(rec)
        return tn

    # -- action sweep (base action*2+4) -------------------------------------
    for a in list(range(0, 7)) + [0x10]:
        tn_rec({"action": a, "weapon": 0x10, "skill": 5, "terrain": 3,
                "heat": 0, "story": 0, "slot": 0},
               {0x5C: a, 0x48: 0x10, 0x02: 0, 0x78: 5},
               base_writes(terrain=3, slot=0), action=a)
    # -- kick base (action ignored) ------------------------------------------
    for a in (0, 2):
        tn_rec({"action": a, "weapon": 0x20, "skill": 5, "terrain": 3,
                "heat": 0, "story": 0, "slot": 0, "kb1": 0, "kb2": 0},
               {0x5C: a, 0x48: 0x20, 0x02: 0, 0x78: 5},
               base_writes(terrain=3, slot=0, weapon=0x20),
               action=a, weapon=0x20)
    # -- skill sweep 0..15 + 0xFF (indexing past the 13 documented) -----------
    for s in list(range(0, 16)) + [0xFF]:
        tn_rec({"action": 2, "weapon": 0x10, "skill": s, "terrain": 0,
                "heat": 0, "story": 0, "slot": 0},
               {0x5C: 2, 0x48: 0x10, 0x02: 0, 0x78: s},
               base_writes(slot=0), skill=s)
    # -- terrain sweep (signed cbw probe) ------------------------------------
    for t in (0, 1, 2, 5, 0x7F, 0x80, 0xFF):
        tn_rec({"action": 2, "weapon": 0x10, "skill": 5, "terrain": t,
                "heat": 0, "story": 0, "slot": 0},
               {0x5C: 2, 0x48: 0x10, 0x02: 0, 0x78: 5},
               base_writes(terrain=t, slot=0), terrain=t)
    # -- heat sweep, party pool [BX+0x6E] -------------------------------------
    for h in (0, 7, 8, 12, 13, 16, 17, 23, 24, 31):
        tn_rec({"action": 2, "weapon": 0x10, "skill": 5, "terrain": 0,
                "heat": h, "story": 0, "slot": 0},
               {0x5C: 2, 0x48: 0x10, 0x02: 0, 0x78: 5},
               base_writes(heat=h, slot=0), heat=h)
    # -- heat sweep, enemy pool [BX+0x66] -------------------------------------
    for h in (7, 8, 13, 17, 24):
        tn_rec({"action": 2, "weapon": 0x10, "skill": 5, "terrain": 0,
                "heat": h, "story": 0, "slot": 12},
               {0x5C: 2, 0x48: 0x10, 0x02: 12, 0x78: 5},
               base_writes(heat=h, slot=12), heat=h, slot=12)
    # -- slot 4..11: heat/story skipped ----------------------------------------
    tn_rec({"action": 2, "weapon": 0x10, "skill": 5, "terrain": 0,
            "heat": 24, "story": 1, "slot": 4, "note": "skip path"},
           {0x5C: 2, 0x48: 0x10, 0x02: 4, 0x78: 5},
           base_writes(heat=24, story=1, slot=4), heat=24, story=1, slot=4)
    # -- story byte ------------------------------------------------------------
    for st in (0, 1, 0xFF):
        tn_rec({"action": 2, "weapon": 0x10, "skill": 5, "terrain": 0,
                "heat": 0, "story": st, "slot": 0},
               {0x5C: 2, 0x48: 0x10, 0x02: 0, 0x78: 5},
               base_writes(story=st, slot=0), story=st)
    for st in (0, 1):
        tn_rec({"action": 2, "weapon": 0x10, "skill": 5, "terrain": 0,
                "heat": 0, "story": st, "slot": 12},
               {0x5C: 2, 0x48: 0x10, 0x02: 12, 0x78: 5},
               base_writes(story=st, slot=12), story=st, slot=12)
    # -- kick 1B44 popcount grid (skill table 0 to isolate) --------------------
    combos = [(b1, 0) for b1 in range(8)] + [(0, b2) for b2 in range(1, 8)] \
        + [(0xF8, 0), (0xFF, 0xFF)]
    for kb1, kb2 in combos:
        tn_rec({"action": 0, "weapon": 0x20, "skill": 0, "terrain": 0,
                "heat": 0, "story": 0, "slot": 0, "kb1": kb1, "kb2": kb2},
               {0x5C: 0, 0x48: 0x20, 0x02: 0, 0x78: 0},
               base_writes(kb1=kb1, kb2=kb2, slot=0, weapon=0x20),
               action=0, weapon=0x20, skill=0, kb1=kb1, kb2=kb2)

    # -- to-hit gates: fixed 2D6 vs TN-1/TN/TN+1 ------------------------------
    for seed, site, entry, stops, mfile in (
            (SEED, "1465:0A42", TO_A, (TO_A_MISS, TO_A_HIT), TO_A_FILE),
            ((145, 184, 155), "1465:0A42", TO_A, (TO_A_MISS, TO_A_HIT),
             TO_A_FILE),
            (SEED, "1465:07DE", TO_C, (TO_C_LT, TO_C_GE), TO_C_FILE)):
        # fixed roll for this seed
        s = seed
        d1, s = replica_die(s)
        d2, s = replica_die(s)
        fixed = d1 + d2
        for tn in (fixed - 1, fixed, fixed + 1):
            hit, roll, after, err = emu.run_tohit(entry, stops, tn, seed)
            assert err is None, "tohit run failed %s" % err
            assert roll == fixed, "roll moved: %s vs %s" % (roll, fixed)
            # draws consumed: step the replica to the observed post-state
            cur = tuple(seed)
            drawn = 0
            while tuple(cur) != tuple(after) and drawn <= 64:
                cur = replica_next(cur)[1]
                drawn += 1
            assert tuple(cur) == tuple(after), "state unreachable"
            want_hit = not (roll < tn)
            rec = {"kind": "tohit", "site": site,
                   "site_file": "0x%x" % mfile, "seed": list(seed), "tn": tn,
                   "d1": d1, "d2": d2, "roll": roll, "draws": drawn,
                   "rng_after": list(after), "hit": hit,
                   "rule": "roll<TN->miss", "rule_ok": hit == want_hit}
            records.append(rec)
            if hit != want_hit:
                fails.append(rec)

    agree = sum(1 for r in records if r["kind"] == "tn" and r["agree"])
    ntn = sum(1 for r in records if r["kind"] == "tn")
    rok = sum(1 for r in records if r["kind"] == "tohit" and r["rule_ok"])
    nto = sum(1 for r in records if r["kind"] == "tohit")

    meta = {"tool": "tools/unicorn/tn_bench.py",
            "unbtech_sha256": SHA, "n": len(records),
            "note": "TN slice 1465:0297-0428 (file 0x16517 len 0x191) + "
                    "to-hit gates 0A42/07DE, all shipped bytes verbatim; "
                    "skill table = image bytes (file 0x3c7ca); other pools "
                    "crafted runtime state; TN slice draws=0 asserted; "
                    "c_tn = btech-c --shot op=tn (combat_target_number)",
            "anchors": {
                "tn_slice_file": "0x%x" % TN_FILE, "tn_len": "0x%x" % TN_LEN,
                "i144_file": "0x%x" % I144_FILE, "i144_map": "0x%x" % I144_MAP,
                "f2dc_map2": "0x%x" % F2DC_MAP2, "skill_file": "0x%x" % SKILL_FILE,
                "skill_image_0_32": SKILL_IMG.hex(),
                "tohit_A_file": "0x%x" % TO_A_FILE,
                "tohit_C_file": "0x%x" % TO_C_FILE},
            "addrs": {
                "action": "[BP-92]", "weapon": "[BP-72]", "slot": "[BP-2]",
                "skill_idx": "[BP+SI-120] SI=[BP-40]",
                "terrain": "[0x5654:BX+0x32C6] BX=0x30*slot",
                "skill": "[0x5656:BX+0x2D1A]",
                "story_party": "[0x5648:SI-14437] SI=0x7D*slot (=+0xC79B)",
                "story_enemy": "[0x5648:SI-15437] (=+0xC3B3)",
                "heat_party": "[0x5650:BX+0x6E]", "heat_enemy": "[0x5650:BX+0x66]",
                "kick1": "[0x558E:BX-14556] BX=0x7D*slot+0x24 (=+0xC748)",
                "kick2": "[0x558E:BX-14556] BX=0x7D*slot+0x25 (=+0xC749)"}}
    with open(CORPUS, "w") as f:
        json.dump({"meta": meta, "records": records}, f, indent=1)

    # -- selftest pin: first 3 records reproduce ------------------------------
    for rec in [r for r in records if r["kind"] == "tn"][:3]:
        i = rec["inputs"]
        tn2, after2, err2 = emu.run_tn(
            {0x5C: i["action"], 0x48: i["weapon"], 0x02: i["slot"],
             0x78: i["skill"], 0x42: 0x0B, 0x40: 0},
            SEGS, base_writes(terrain=i["terrain"], slot=i["slot"]), SEED)
        assert err2 is None and tn2 == rec["tn"] and \
            tuple(after2) == tuple(rec["rng_after"]), \
            "selftest pin drift on %r" % (i,)
    print("SELFTEST OK (first 3 tn records reproduce)")

    print("agree %d/%d (tn vs combat_target_number)" % (agree, ntn))
    print("rule %d/%d (tohit roll<TN->miss)" % (rok, nto))
    for i, r in enumerate(fails):
        if r["kind"] == "tn":
            print("D2-%d tn=%d c_tn=%d inputs=%s" % (i, r["tn"], r["c_tn"],
                                                     r["inputs"]))
        else:
            print("D3-%d site=%s roll=%d tn=%d hit=%s" % (i, r["site"],
                                                         r["roll"], r["tn"],
                                                         r["hit"]))
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
