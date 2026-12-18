#!/usr/bin/env python3
"""
BLD <-> JSON Converter
======================
BLD_to_JSON: Parse BLD files into structured JSON with annotations.
JSON_to_BLD: Reassemble JSON back into exact binary BLD format (round-trip safe).

Verified container layout (2026-12-18):
  raw[0:2]        little-endian payload length (== filesize - 2 for all 26)
  raw[2:2+plen]   encrypted payload; fn1F3D_063B copies this to 3092:00A0
  fn0FDC_1D30 decrypts the first min(plen, 0x2328) payload bytes in place:
      b = ((b + 0x29) & 0xFF) ^ 0xE9
  fn0FDC_01C0 starts bytecode IP=0 at payload byte 0 (= raw file offset 2).

There is NO plaintext 8-byte header/signature/content-type in the file.  The
old "header" bytes and pre-0xA0 "rawmeta" were ciphertext / a wrong domain
base.  The decrypted payload is literal ASCII for text (no post-decrypt
cipher mapping) and structural bytes 0x80-0xE3 + opcodes 0xE4-0xFF.

JSON schema:
  raw_size / payload_len / prefix_hex  -- truthful container metadata
  header                               -- format/decrypt metadata (no fake
                                          file_type/signature/content_type)
  blocks[]                             -- covers payload bytes from offset 0
    offset  payload-relative offset (0 == raw file offset 2)
    bytes   RAW (encrypted) payload bytes, so JSON->BLD is byte-identical
    type/annotation/decoded/operands -- decoded (game-domain) annotations

F3/F9 inline target tables are recorded as `jumptable` blocks.  Their length
is found with the documented scan-ahead heuristic: consume LE words while the
word is inside the payload.  Exact menu option counts are runtime-only.
"""

import os
import json
import sys

DECRYPT_ADD = 0x29
DECRYPT_XOR = 0xE9
DECRYPT_LEN = 0x2328
PAYLOAD_OFFSET = 2

# ============================================================
# OPCODE DEFINITIONS (operand sizes in bytes, excluding opcode)
# ============================================================
OPCODES = {
    0xE4: ('WRITE_CHAR', 1, 'Read 1 byte operand, write as char'),
    0xE5: ('ADD_CREDITS', 2, 'Read 2-byte signed LE, add to credits'),
    0xE6: ('SET_CURSOR_XY', 4, 'Read 2x2-byte signed LE, set X and Y'),
    0xE7: ('CMP_CURSOR_X', 4, 'Read 2-byte LE value + 2-byte LE jump target'),
    0xE8: ('RNG_CHECK', 3, 'Read 1 byte mask + 2-byte LE jump target'),
    0xE9: ('CALL_ROOM_HANDLER', 1, 'Read 1 byte, dispatch room handler'),
    0xEA: ('COND_STATE_ACTION', 2, 'Read cond + action bytes'),
    0xEB: ('CHECK_FLAG_EB', 2, 'If flag_d451: jump (2-byte target). Else skip 2'),
    0xEC: ('CHECK_FLAG_EC', 2, 'If flag_d450: jump (2-byte target). Else skip 2'),
    0xED: ('UNIT_CHECK_LOOP', 4, 'Read idx + thresh + 2-byte LE jump target'),
    0xEE: ('SPEND_CREDITS', 2, 'Read 2-byte signed LE, deduct from credits'),
    0xEF: ('CHECK_CREDITS', 4, 'Read 2-byte LE value + 2-byte LE jump target'),
    0xF0: ('SET_TEXT_MARGINS', 2, 'Read 2 bytes: left, right margin'),
    0xF1: ('ADD_TO_STATE', 2, 'Read 2 bytes (index, value). state[index] += value'),
    0xF2: ('ROOM_DESCRIPTION', 0, 'Render room description text'),
    0xF3: ('SHOP_INTERACTION', 1, 'Read 1 byte index; inline target table follows'),
    0xF4: ('SET_STATE_VALUE', 2, 'Read 2 bytes (index, value). state[index] = value'),
    0xF5: ('SHOP_DISPATCH', 1, 'Read 1 byte case -> call fn1CD3_0004(case)'),
    0xF6: ('CHECK_CONDITION', 2, 'Yes/No prompt; jump to 2-byte LE target'),
    0xF7: ('STATE_COND_CHECK', 3, 'Read 1 byte idx + 2-byte LE target; jump if state[idx]!=0'),
    0xF8: ('JUMP_FORWARD', 2, 'Read 2-byte WORD -> absolute jump target'),
    0xF9: ('JUMP_INDEXED', 1, 'Read 1 byte menuId; inline target table follows'),
    0xFA: ('DRAW_SPRITE', 1, 'Read 1 byte sprite ID'),
    0xFB: ('ADVANCE_INPUT', 0, 'Wait for keypress'),
    0xFC: ('RENDER_TEXT', 0, 'Flush/render preceding literal text bytes'),
    0xFD: ('SET_FONT2', 0, 'Set font/display parameters'),
    0xFE: ('SET_FONT', 1, 'Read 1 byte font ID'),
    0xFF: ('EXIT', 0, 'Stop interpreter'),
}

NARRATIVE_MARKERS = {
    0x9E: 'narrative',
    0x9C: 'dialogue',
    0x9B: 'thought',
    0x9F: 'directed',
    0xA5: 'continuation',
}


def split_container(raw):
    """Split raw .BLD bytes into (payload_len, raw_prefix, raw_payload, plain_view).

    plain_view is the decrypted bytecode domain: only the first
    min(payload_len, len(raw_payload), 0x2328) payload bytes are decrypted.
    """
    if len(raw) < PAYLOAD_OFFSET:
        raise ValueError('BLD file shorter than 2-byte payload-length prefix')
    payload_len = raw[0] | (raw[1] << 8)
    raw_prefix = raw[:PAYLOAD_OFFSET]
    raw_payload = raw[PAYLOAD_OFFSET:]
    plain = bytearray(raw_payload)
    decrypt_n = min(payload_len, len(raw_payload), DECRYPT_LEN)
    for i in range(decrypt_n):
        plain[i] = ((plain[i] + DECRYPT_ADD) & 0xFF) ^ DECRYPT_XOR
    return payload_len, raw_prefix, raw_payload, plain


def _is_structured_marker(b):
    return 0x80 <= b <= 0xE3


# ============================================================
# BLD PARSER -> JSON
# ============================================================
class BldParser:
    def __init__(self, data):
        self.data = data
        self.payload_len, self.prefix, self.raw_payload, self.plain = split_container(data)
        self.blocks = []
        self.offset = 0  # payload-relative offset (0 == raw file offset 2)

    def here(self):
        return self.offset

    def read_byte(self):
        if self.offset >= len(self.plain):
            return None
        b = self.plain[self.offset]
        self.offset += 1
        return b

    def read_bytes(self, n):
        if self.offset + n > len(self.plain):
            return None
        result = bytes(self.plain[self.offset:self.offset + n])
        self.offset += n
        return result

    def peek(self):
        return self.plain[self.offset] if self.offset < len(self.plain) else None

    def skip(self, n):
        self.offset += n

    def add_block(self, size, btype, annotation='', decoded='', opcode=None, operands=None):
        if size == 0:
            return
        raw = self.raw_payload[self.offset - size:self.offset]
        block = {
            'offset': self.offset - size,
            'size': size,
            'bytes': raw.hex(),
            'type': btype,
        }
        if annotation:
            block['annotation'] = annotation
        if decoded:
            block['decoded'] = decoded
        if opcode is not None:
            block['opcode'] = opcode
            block['opcode_name'] = OPCODES.get(opcode, ('UNK', 0, ''))[0]
        if operands:
            block['operands'] = operands
        self.blocks.append(block)

    def parse_text_run(self):
        """Parse a run of literal (already-decrypted) printable ASCII text."""
        start = self.here()
        i = start
        while i < len(self.plain) and 0x20 <= self.plain[i] <= 0x7E:
            i += 1
        length = i - start
        if length > 0:
            text = bytes(self.plain[start:i]).decode('ascii')
            self.skip(length)
            self.add_block(length, 'text', decoded=text)
            return True
        return False

    def parse_inline_table(self):
        """Consume inline absolute jump-target words after F3/F9.

        Heuristic: an entry is a little-endian word whose value lies inside the
        payload image.  The next opcode/text byte makes the following word
        >= 0xE400 or >= text_high<<8, ending the table.  Exact runtime menu
        lengths still depend on menuId/state (open item).
        """
        tstart = self.here()
        n = 0
        limit = len(self.plain)
        while self.here() + 1 < limit:
            word = self.plain[self.here()] | (self.plain[self.here() + 1] << 8)
            if word >= limit:
                break
            self.skip(2)
            n += 1
        if n:
            words = [self.plain[tstart + k * 2]
                     | (self.plain[tstart + k * 2 + 1] << 8)
                     for k in range(n)]
            self.add_block(2 * n, 'jumptable',
                           annotation='targets=' + ','.join(f'{w:04X}' for w in words),
                           operands=words)
        return n

    def parse_opcode(self, op):
        """Parse an opcode (0xE4-0xFF) and its operands."""
        info = OPCODES.get(op)
        if info is None:
            self.read_byte()
            self.add_block(1, 'opcode', annotation=f'unknown_opcode_{op:02x}', opcode=op)
            return

        name, base_opsize, desc = info
        start = self.here()
        self.read_byte()  # consume opcode
        operands = []

        # Target-only conditional/unconditional jumps: 2-byte LE operand.
        if op in (0xEB, 0xEC, 0xF6, 0xF8):
            if self.here() + 2 <= len(self.plain):
                target = self.plain[self.here()] | (self.plain[self.here() + 1] << 8)
                self.skip(2)
                operands = [target]
                annotation = f'{name} -> [{target:04X}]'
                self.add_block(3, 'opcode', annotation=annotation, opcode=op, operands=operands)
            else:
                self.add_block(1, 'opcode', annotation=name, opcode=op)
            return

        if op == 0xE7:
            # CMP_CURSOR_X: 2-byte signed value + 2-byte target.
            if self.here() + 4 <= len(self.plain):
                val = self.plain[self.here()] | (self.plain[self.here() + 1] << 8)
                if val >= 0x8000:
                    val -= 0x10000
                self.skip(2)
                target = self.plain[self.here()] | (self.plain[self.here() + 1] << 8)
                self.skip(2)
                operands = [val, target]
                annotation = f'{name} X={val} jump->[{target:04X}]'
                self.add_block(5, 'opcode', annotation=annotation, opcode=op, operands=operands)
            else:
                self.add_block(1, 'opcode', annotation=name, opcode=op)
            return

        if op == 0xEF:
            # CHECK_CREDITS: 2-byte signed value + 2-byte target.
            if self.here() + 4 <= len(self.plain):
                val = self.plain[self.here()] | (self.plain[self.here() + 1] << 8)
                if val >= 0x8000:
                    val -= 0x10000
                self.skip(2)
                target = self.plain[self.here()] | (self.plain[self.here() + 1] << 8)
                self.skip(2)
                operands = [val, target]
                annotation = f'{name} {val} jump->[{target:04X}]'
                self.add_block(5, 'opcode', annotation=annotation, opcode=op, operands=operands)
            else:
                self.add_block(1, 'opcode', annotation=name, opcode=op)
            return

        if op == 0xE8:
            # RNG_CHECK: 1-byte mask + 2-byte jump target.
            if self.here() + 3 <= len(self.plain):
                mask = self.read_byte()
                target = self.plain[self.here()] | (self.plain[self.here() + 1] << 8)
                self.skip(2)
                operands = [mask, target]
                annotation = f'{name} mask={mask:02x} jump->[{target:04X}]'
                self.add_block(4, 'opcode', annotation=annotation, opcode=op, operands=operands)
            else:
                self.add_block(1, 'opcode', annotation=name, opcode=op)
            return

        if op in (0xF3, 0xF9):
            # SHOP_INTERACTION / JUMP_INDEXED: 1-byte operand + inline table.
            if self.here() + 1 <= len(self.plain):
                operand = self.read_byte()
                label = 'idx' if op == 0xF3 else 'menu'
                self.add_block(2, 'opcode', annotation=f'{name} {label}={operand:02x}',
                               opcode=op, operands=[operand])
                self.parse_inline_table()
            else:
                self.add_block(1, 'opcode', annotation=name, opcode=op)
            return

        if op == 0xF7:
            # STATE_COND_CHECK: 1-byte state index + 2-byte LE target.
            if self.here() + 3 <= len(self.plain):
                idx = self.read_byte()
                target = self.plain[self.here()] | (self.plain[self.here() + 1] << 8)
                self.skip(2)
                operands = [idx, target]
                annotation = f'{name} idx={idx:02x} jump->[{target:04X}]'
                self.add_block(4, 'opcode', annotation=annotation, opcode=op, operands=operands)
            else:
                self.add_block(1, 'opcode', annotation=name, opcode=op)
            return

        if op == 0xED:
            # UNIT_CHECK_LOOP: idx + thresh + 2-byte target (4 operand bytes).
            if self.here() + 4 <= len(self.plain):
                idx = self.read_byte()
                thresh = self.read_byte()
                target = self.plain[self.here()] | (self.plain[self.here() + 1] << 8)
                self.skip(2)
                operands = [idx, thresh, target]
                annotation = f'{name} idx={idx:02x} thresh={thresh:02x} jump->[{target:04X}]'
                self.add_block(5, 'opcode', annotation=annotation, opcode=op, operands=operands)
            else:
                self.add_block(1, 'opcode', annotation=name, opcode=op)
            return

        if op == 0xE6:
            # SET_CURSOR_XY: two 2-byte signed values.
            if self.here() + 4 <= len(self.plain):
                x = self.plain[self.here()] | (self.plain[self.here() + 1] << 8)
                y = self.plain[self.here() + 2] | (self.plain[self.here() + 3] << 8)
                if x >= 0x8000:
                    x -= 0x10000
                if y >= 0x8000:
                    y -= 0x10000
                self.skip(4)
                annotation = f'{name} ({x},{y})'
                self.add_block(5, 'opcode', annotation=annotation, opcode=op, operands=[x, y])
            else:
                self.add_block(1, 'opcode', annotation=name, opcode=op)
            return

        if op == 0xEA:
            # COND_STATE_ACTION: cond byte + action byte.
            if self.here() + 2 <= len(self.plain):
                cond = self.read_byte()
                action = self.read_byte()
                annotation = f'{name} cond={cond:02x} action={action:02x}'
                self.add_block(3, 'opcode', annotation=annotation, opcode=op,
                               operands=[cond, action])
            else:
                self.add_block(1, 'opcode', annotation=name, opcode=op)
            return

        # Standard fixed-size operand opcodes.
        if base_opsize > 0:
            ops = self.read_bytes(base_opsize)
            if ops is None:
                self.add_block(1, 'opcode', annotation=name, opcode=op)
                return
            operands = list(ops)
            if base_opsize == 1:
                annotation = f'{name} op={ops[0]:02x}'
            elif base_opsize == 2:
                annotation = f'{name} {ops[0]:02x} {ops[1]:02x}'
            else:
                annotation = f'{name} ops={ops.hex()}'
            self.add_block(1 + base_opsize, 'opcode', annotation=annotation,
                           opcode=op, operands=operands)
        else:
            self.add_block(1, 'opcode', annotation=name, opcode=op)

    def parse(self):
        while self.offset < len(self.plain):
            b = self.peek()
            if b is None:
                break

            if b == 0x00:
                self.read_byte()
                self.add_block(1, 'null')
            elif b == 0x0D:
                self.read_byte()
                self.add_block(1, 'control', annotation='cr')
            elif b == 0x0A:
                self.read_byte()
                self.add_block(1, 'control', annotation='lf')
            elif b == 0x09:
                self.read_byte()
                self.add_block(1, 'control', annotation='tab')
            elif b == 0x13:
                self.read_byte()
                self.add_block(1, 'control', annotation='pad')
            elif b in (0x02, 0x06):
                self.read_byte()
                self.add_block(1, 'control', annotation=f'break_{b:02x}')
            elif b < 0x20:
                self.read_byte()
                self.add_block(1, 'control', annotation=f'ctrl_{b:02x}')
            elif b < 0x7F:
                # Literal (already-decrypted) ASCII text.
                self.parse_text_run()
            elif b < 0x80:
                self.read_byte()
                self.add_block(1, 'control', annotation=f'ctrl_{b:02x}')
            elif _is_structured_marker(b):
                self.read_byte()
                annotation = NARRATIVE_MARKERS.get(b, f'marker_{b:02x}')
                self.add_block(1, 'marker', annotation=annotation)
            else:
                self.parse_opcode(b)

    def to_dict(self):
        header = {
            'format': 'BLD',
            'prefix_size': PAYLOAD_OFFSET,
            'payload_len': self.payload_len,
            'payload_offset': PAYLOAD_OFFSET,
            'decrypt_scope': f'payload[0:min(payload_len,{DECRYPT_LEN})]',
            'decrypt_add': DECRYPT_ADD,
            'decrypt_xor': DECRYPT_XOR,
            'decrypt_max_bytes': DECRYPT_LEN,
            'has_plaintext_header': False,
        }
        return {
            'filename': '',
            'raw_size': len(self.data),
            'payload_len': self.payload_len,
            'prefix_hex': self.prefix.hex(),
            'header': header,
            'blocks': self.blocks,
        }


# ============================================================
# JSON -> BLD ASSEMBLER
# ============================================================
def json_to_bld(json_data):
    """Reassemble BLD binary from JSON data. Round-trip safe."""
    prefix_hex = json_data.get('prefix_hex')
    if prefix_hex is None:
        prefix_hex = json_data.get('header', {}).get('prefix_hex', '')
    raw_bytes = bytearray(bytes.fromhex(prefix_hex))

    for block in json_data['blocks']:
        raw_bytes.extend(bytes.fromhex(block['bytes']))

    return bytes(raw_bytes)


# ============================================================
# MAIN
# ============================================================
def main():
    repo_root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    bld_dir = os.path.join(repo_root, "original", "bld")

    if len(sys.argv) > 1:
        cmd = sys.argv[1]

        if cmd == 'to-json':
            target = sys.argv[2] if len(sys.argv) > 2 else bld_dir
            if os.path.isdir(target):
                for fname in sorted(os.listdir(target)):
                    if not fname.upper().endswith('.BLD'):
                        continue
                    fpath = os.path.join(target, fname)
                    _bld_to_json(fpath)
            else:
                _bld_to_json(target)
            return 0

        if cmd == 'to-bld':
            src = sys.argv[2]
            _json_to_bld_file(src)
            return 0

        if cmd == 'roundtrip':
            target = sys.argv[2] if len(sys.argv) > 2 else bld_dir
            return _test_roundtrip(target)

        if cmd == 'help':
            print("Usage:")
            print("  python3 bld_json_converter.py to-json [file|dir]  -- Convert BLD to JSON")
            print("  python3 bld_json_converter.py to-bld file.json     -- Convert JSON to BLD")
            print("  python3 bld_json_converter.py roundtrip [dir]      -- Test round-trip conversion")
            return

    # Default: convert all BLD files in the source directory
    print(f"BLD <-> JSON Converter")
    print(f"{'='*60}")
    if os.path.isdir(bld_dir):
        for fname in sorted(os.listdir(bld_dir)):
            if not fname.upper().endswith('.BLD'):
                continue
            fpath = os.path.join(bld_dir, fname)
            _bld_to_json(fpath)
    print(f"\nDone. JSON files written to json/ directory.")


def _bld_to_json(fpath):
    with open(fpath, 'rb') as f:
        data = f.read()

    parser = BldParser(data)
    parser.parse()
    result = parser.to_dict()
    result['filename'] = os.path.basename(fpath)

    json_dir = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "json")
    os.makedirs(json_dir, exist_ok=True)
    json_path = os.path.join(json_dir, os.path.basename(fpath) + '.json')
    with open(json_path, 'w') as f:
        json.dump(result, f, indent=2)
    blocks = len(result['blocks'])
    print(f"  {os.path.basename(fpath):20s} -> {os.path.basename(json_path):25s} ({blocks} blocks, {len(data)} bytes)")


def _json_to_bld_file(json_path):
    with open(json_path, 'r') as f:
        data = json.load(f)
    bld_bytes = json_to_bld(data)
    bld_path = json_path.replace('.json', '') if json_path.endswith('.json') else json_path + '.bld'
    with open(bld_path, 'wb') as f:
        f.write(bld_bytes)
    print(f"  {os.path.basename(json_path):25s} -> {os.path.basename(bld_path):20s} ({len(bld_bytes)} bytes)")


def _test_roundtrip(target_dir):
    """Test round-trip: BLD -> JSON -> BLD, verify binary identity."""
    print(f"Round-trip test: {target_dir}")
    print(f"{'='*60}")
    all_pass = True
    for fname in sorted(os.listdir(target_dir)):
        if not fname.upper().endswith('.BLD'):
            continue
        fpath = os.path.join(target_dir, fname)
        with open(fpath, 'rb') as f:
            original = f.read()

        # BLD -> JSON
        parser = BldParser(original)
        parser.parse()
        result = parser.to_dict()
        result['filename'] = fname

        # JSON -> BLD
        reassembled = json_to_bld(result)

        # Compare
        if original == reassembled:
            print(f"  OK   {fname:20s} {len(original)} bytes -- IDENTICAL")
        else:
            diff_pos = -1
            for i in range(min(len(original), len(reassembled))):
                if original[i] != reassembled[i]:
                    diff_pos = i
                    break
            print(f"  FAIL {fname:20s} DIFFERS at offset {diff_pos} "
                  f"(orig={len(original)}b, recon={len(reassembled)}b)")
            all_pass = False

    if all_pass:
        print(f"\nAll files pass round-trip test!")
    else:
        print(f"\nSome files FAILED round-trip test.")
    return 0 if all_pass else 1


if __name__ == '__main__':
    raise SystemExit(main())
