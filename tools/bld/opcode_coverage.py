#!/usr/bin/env python3
"""
BLD opcode coverage -- exact container/decrypt domain enumerator.

Container (verified 2026-12-18):
  raw[0:2]       = little-endian payload length (== filesize - 2 for all 26)
  raw[2:2+plen]  = encrypted payload; fn1F3D_063B copies it to 3092:00A0
  fn0FDC_1D30 decrypts the first min(plen, 0x2328) payload bytes in place:
      b = ((b + 0x29) & 0xFF) ^ 0xE9
  fn0FDC_01C0 starts bytecode IP=0 at payload byte 0 (= raw file offset 2).

The authoritative bytecode view is therefore:
    decrypt(raw[2:2+min(plen,0x2328)])  then walk from payload offset 0.

Decrypted bytes:
  < 0x80   literal ASCII text / control bytes (no substitution after decrypt)
  0x80-E3  structural markers (no-ops; includes narrative mode markers)
  E4-FF    opcodes (operand sizes below, verified against Reko + r2)

F3/F9 are followed by inline absolute-word target tables.  A linear walk cannot
know the runtime menu/state count, so this tool consumes words while the LE
word value is inside the payload (same scan-ahead heuristic as the JSON
converter); this also keeps table data from being counted as opcodes/text.

This is a *linear* walk: it does not follow jumps / conditional skips, so it
counts every opcode slot present in the stream (a superset of what a given
playthrough executes). Report is by opcode, with the files it appears in.
"""
import glob
import os
import sys
import collections

# operand bytes following the opcode (0xE4-0xFF), excluding opcode
OPLEN = {
    0xE4: 1, 0xE5: 2, 0xE6: 4, 0xE7: 4, 0xE8: 3, 0xE9: 1, 0xEA: 2, 0xEB: 2, 0xEC: 2,
    0xED: 4, 0xEE: 2, 0xEF: 4, 0xF0: 2, 0xF1: 2, 0xF2: 0, 0xF3: 1, 0xF4: 2, 0xF5: 1,
    0xF6: 2, 0xF7: 3, 0xF8: 2, 0xF9: 1, 0xFA: 1, 0xFB: 0, 0xFC: 0, 0xFD: 0, 0xFE: 1,
    0xFF: 0,
}
NAMES = {
    0xE4: "WRITE_CHAR", 0xE5: "ADD_CREDITS", 0xE6: "SET_CURSOR_XY", 0xE7: "CMP_CURSOR_X",
    0xE8: "RNG_CHECK", 0xE9: "CALL_ROOM_HANDLER", 0xEA: "COND_STATE_ACTION",
    0xEB: "CHECK_FLAG_EB", 0xEC: "CHECK_FLAG_EC", 0xED: "UNIT_CHECK_LOOP",
    0xEE: "SPEND_CREDITS", 0xEF: "CHECK_CREDITS", 0xF0: "SET_TEXT_MARGINS",
    0xF1: "ADD_TO_STATE", 0xF2: "ROOM_DESCRIPTION", 0xF3: "SHOP_INTERACTION",
    0xF4: "SET_STATE_VALUE", 0xF5: "SHOP_DISPATCH", 0xF6: "CHECK_CONDITION",
    0xF7: "STATE_COND_CHECK", 0xF8: "JUMP_FORWARD", 0xF9: "JUMP_INDEXED",
    0xFA: "DRAW_SPRITE", 0xFB: "ADVANCE_INPUT", 0xFC: "RENDER_TEXT", 0xFD: "SET_FONT2",
    0xFE: "SET_FONT", 0xFF: "STOP_INTERPRETER",
}

DECRYPT_ADD = 0x29
DECRYPT_XOR = 0xE9
DECRYPT_LEN = 0x2328
PAYLOAD_OFFSET = 2


def decrypt_payload(raw: bytes) -> bytes:
    """Return decrypted payload bytecode view (offset 0 == raw offset 2)."""
    plen = raw[0] | (raw[1] << 8)
    payload = bytearray(raw[PAYLOAD_OFFSET:PAYLOAD_OFFSET + plen])
    for i in range(min(len(payload), DECRYPT_LEN)):
        payload[i] = ((payload[i] + DECRYPT_ADD) & 0xFF) ^ DECRYPT_XOR
    return bytes(payload)


def walk(path):
    buf = decrypt_payload(open(path, "rb").read())
    ip = 0
    counts = collections.Counter()
    text = []
    while ip < len(buf):
        b = buf[ip]
        if b < 0x80:                      # literal ASCII text / control byte
            if 0x20 <= b <= 0x7E:
                text.append(chr(b))
            elif b in (0x0D, 0x0A):
                text.append("\n")
            ip += 1
            continue
        if b >= 0xE4:                     # opcode
            counts[b] += 1
            ip += 1
            if b in (0xF3, 0xF9):         # operand + inline absolute-word table
                ip += 1                   # one-byte state/menu operand
                while ip + 1 < len(buf):
                    word = buf[ip] | (buf[ip + 1] << 8)
                    if word >= len(buf):
                        break
                    ip += 2
                continue
            ip += OPLEN[b]
            continue
        ip += 1                            # structural marker (0x80-0xE3)
    return counts, "".join(text)


def main():
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    files = sorted(glob.glob(os.path.join(root, "original", "bld", "*.BLD")))
    if not files:
        print("no BLD files found under original/bld/", file=sys.stderr)
        return 1
    total = collections.Counter()
    per_op_files = collections.defaultdict(set)
    per_file = {}
    for f in files:
        name = os.path.basename(f)[:-4]
        counts, _ = walk(f)
        per_file[name] = sum(counts.values())
        for op, n in counts.items():
            total[op] += n
            per_op_files[op].add(name)

    print(f"files={len(files)}  total opcode slots={sum(total.values())}")
    print(f"{'op':>4} {'name':<20} {'count':>6} {'#files':>6}")
    for op in range(0xE4, 0x100):
        mark = "" if op in total else "  <-- NOT SEEN"
        print(f" 0x{op:02X} {NAMES.get(op,'?'):<20} {total.get(op,0):>6} {len(per_op_files[op]):>6}{mark}")
    print(f"distinct seen: {len(total)}/28")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
