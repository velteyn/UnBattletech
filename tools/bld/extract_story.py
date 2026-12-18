#!/usr/bin/env python3
"""
Extract clean story text from all .BLD files.

Verified container/decrypt domain (2026-12-18):
  raw[0:2]       little-endian payload length (== filesize - 2 for all 26)
  raw[2:2+plen]  encrypted payload copied to 3092:00A0 by fn1F3D_063B
  fn0FDC_1D30 decrypts min(plen, 0x2328) payload bytes from offset 0:
      b = ((b + 0x29) & 0xFF) ^ 0xE9
  fn0FDC_01C0 starts at payload offset 0; decrypted text bytes are literal
  ASCII (no substitution/cipher mapping after decrypt).

The extractor walks the decrypted payload linearly, skips opcode operands and
inline F3/F9 target tables, and emits printable literal text runs in stream
order.  No synthetic narrative markers are invented: line breaks come from
CR/LF bytes and renderer control pairs (0x06 xx) are skipped.
"""

import os

DECRYPT_ADD = 0x29
DECRYPT_XOR = 0xE9
DECRYPT_LEN = 0x2328
PAYLOAD_OFFSET = 2

# operand byte counts following opcode (0xE4-0xFF)
OPLEN = {
    0xE4: 1, 0xE5: 2, 0xE6: 4, 0xE7: 4, 0xE8: 3, 0xE9: 1, 0xEA: 2, 0xEB: 2, 0xEC: 2,
    0xED: 4, 0xEE: 2, 0xEF: 4, 0xF0: 2, 0xF1: 2, 0xF2: 0, 0xF3: 1, 0xF4: 2, 0xF5: 1,
    0xF6: 2, 0xF7: 3, 0xF8: 2, 0xF9: 1, 0xFA: 1, 0xFB: 0, 0xFC: 0, 0xFD: 0, 0xFE: 1,
    0xFF: 0,
}


def decrypt_payload(raw):
    """Return (payload_len, decrypted payload bytes) for a raw .BLD file."""
    if len(raw) < PAYLOAD_OFFSET:
        return 0, b''
    plen = raw[0] | (raw[1] << 8)
    payload = bytearray(raw[PAYLOAD_OFFSET:PAYLOAD_OFFSET + plen])
    for i in range(min(len(payload), DECRYPT_LEN)):
        payload[i] = ((payload[i] + DECRYPT_ADD) & 0xFF) ^ DECRYPT_XOR
    return plen, bytes(payload)


def extract_text_runs(payload):
    """Extract literal-ASCII text runs from a decrypted payload."""
    runs = []
    cur = []

    def flush():
        if not cur:
            return
        text = ''.join(cur).replace('\r\n', '\n').replace('\r', '\n')
        lines = [line.rstrip() for line in text.split('\n')]
        cleaned = '\n'.join(lines).strip('\n')
        if cleaned.strip():
            runs.append(cleaned)
        cur.clear()

    ip = 0
    n = len(payload)
    while ip < n:
        b = payload[ip]
        if 0x20 <= b <= 0x7E:
            cur.append(chr(b))
            ip += 1
            continue
        if b in (0x0D, 0x0A):
            cur.append('\n')
            ip += 1
            continue
        if b == 0x06 and ip + 1 < n:
            # Text-renderer colour/attribute control pair (0x06, operand).
            ip += 2
            continue
        if b in (0x02, 0x09, 0x13) and ip + 1 < n:
            # Renderer controls with one operand byte (bg, cursor-X, pad).
            ip += 2
            continue
        if b < 0x80:
            # 0x00 string terminator or other control: end current run.
            flush()
            ip += 1
            continue

        flush()
        if b >= 0xE4:
            ip += 1
            if b in (0xF9, 0xF3):
                ip += 1  # one-byte state/menu operand
                # Inline absolute-word target table (same heuristic as converter).
                while ip + 1 < n:
                    word = payload[ip] | (payload[ip + 1] << 8)
                    if word >= n:
                        break
                    ip += 2
                continue
            ip += OPLEN[b]
        else:
            ip += 1  # structural marker 0x80-0xE3
    flush()
    return runs


def extract_dialogue(data):
    """Compatibility name: return literal text runs from raw .BLD bytes."""
    _, payload = decrypt_payload(data)
    return extract_text_runs(payload)


def main():
    repo_root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    bld_dir = os.path.join(repo_root, "original", "bld")
    output = []

    files_order = [
        'TRAINING.BLD', 'BARRACKS.BLD', 'BARRACK2.BLD', 'LOUNGE.BLD',
        'CITADEL.BLD', 'COMSTAR.BLD', 'WEAPON.BLD', 'WEAPON2.BLD',
        'ARMOR.BLD', 'CLOTHES.BLD', 'HOSPITAL.BLD', 'GARAGE.BLD',
        'REPAIR.BLD', 'THEATER.BLD', 'PARTY.BLD', 'MAYOR.BLD',
        'FROB.BLD', 'HUT.BLD', 'FINDIT.BLD', 'INSTRUCT.BLD',
        'VIEWDISK.BLD', 'JAIL.BLD', 'ARENA.BLD', 'ENTRANCE.BLD',
        'ENDMECH.BLD', 'WINSCENE.BLD',
    ]

    file_descriptions = {
        'TRAINING.BLD': 'Training Center — Main story hub',
        'BARRACKS.BLD': 'Cadet barracks',
        'BARRACK2.BLD': 'Destroyed barracks scene',
        'LOUNGE.BLD': 'Lounge — Rick Atlas meeting',
        'CITADEL.BLD': 'Citadel — Attack sequence',
        'COMSTAR.BLD': 'ComStar — Banking/stock market',
        'WEAPON.BLD': 'Weapon Shop',
        'WEAPON2.BLD': 'Weapon Shop (post-attack variant)',
        'ARMOR.BLD': 'Armor Shop',
        'CLOTHES.BLD': 'Clothes Shop',
        'HOSPITAL.BLD': 'Hospital — Medical services',
        'GARAGE.BLD': 'Garage — Mech parking',
        'REPAIR.BLD': 'Repair Center — Tech recruitment',
        'THEATER.BLD': 'Theater entertainment',
        'PARTY.BLD': "Kuritan party — Rex's rescue",
        'MAYOR.BLD': "Mayor's house — Newspaper, holodisk",
        'FROB.BLD': 'Frob — Holographic face puzzle',
        'HUT.BLD': "Tellhim's hut — Puzzle gauntlet",
        'FINDIT.BLD': 'World map clue search',
        'INSTRUCT.BLD': "Jeremiah's cache instruction note",
        'VIEWDISK.BLD': "Jeremiah's holodisk (damaged)",
        'JAIL.BLD': 'Internment center jailbreak',
        'ARENA.BLD': 'Mech combat arena',
        'ENTRANCE.BLD': 'Star League cache entrance',
        'ENDMECH.BLD': 'Endgame — Phoenix Hawk LAM',
        'WINSCENE.BLD': 'Endgame — Hyperpulse Generator',
    }

    written = 0
    for fname in files_order:
        fpath = os.path.join(bld_dir, fname)
        if not os.path.exists(fpath):
            continue
        with open(fpath, 'rb') as f:
            data = f.read()

        payload_len, payload = decrypt_payload(data)
        runs = extract_text_runs(payload)
        text = '\n'.join(runs)
        desc = file_descriptions.get(fname, '')

        output.append(f"{'='*72}")
        output.append(f"  {fname}  ({len(data)} bytes, payload {payload_len} bytes)")
        if desc:
            output.append(f"  {desc}")
        output.append(f"{'='*72}")
        output.append('')
        output.append(text)
        output.append('')
        output.append('')
        written += 1

    story_path = os.path.join(repo_root, 'docs', 'story', 'STORY_TEXT.txt')
    with open(story_path, 'w') as f:
        f.write('\n'.join(output))
    print(f"Story text extracted to: {story_path}")
    print(f"Total files: {written}")


if __name__ == '__main__':
    main()
