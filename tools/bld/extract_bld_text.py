#!/usr/bin/env python3
"""
Extract literal-ASCII strings from decrypted .BLD payloads.

Container/decrypt domain (verified 2026-12-18):
  raw[0:2] = little-endian payload length; raw[2:2+plen] = encrypted payload
  fn0FDC_1D30 decrypts min(plen, 0x2328) bytes from payload offset 0 via
  ((b + 0x29) & 0xFF) ^ 0xE9.  Decrypted text is literal ASCII.

(Replaces the old raw-file printable-byte heuristic, which never decrypted.)
"""
import os

DECRYPT_ADD = 0x29
DECRYPT_XOR = 0xE9
DECRYPT_LEN = 0x2328


def decrypt_payload(raw):
    if len(raw) < 2:
        return b''
    plen = raw[0] | (raw[1] << 8)
    payload = bytearray(raw[2:2 + plen])
    for i in range(min(len(payload), DECRYPT_LEN)):
        payload[i] = ((payload[i] + DECRYPT_ADD) & 0xFF) ^ DECRYPT_XOR
    return bytes(payload)


def extract_strings_from_file(filepath):
    with open(filepath, 'rb') as f:
        raw = f.read()
    payload = decrypt_payload(raw)

    strings = []
    current = []
    for byte in payload:
        if 32 <= byte <= 126:  # printable ASCII
            current.append(chr(byte))
        else:
            if len(current) >= 4:
                strings.append(''.join(current))
            current.clear()
    if len(current) >= 4:
        strings.append(''.join(current))
    return strings


def main():
    repo_root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    directory = os.path.join(repo_root, "original", "bld")
    output_file = os.path.join(repo_root, "tools", "bld", "bld_strings.txt")

    all_strings = {}
    for filename in sorted(os.listdir(directory)):
        if filename.upper().endswith(".BLD"):
            path = os.path.join(directory, filename)
            strs = extract_strings_from_file(path)
            if strs:
                all_strings[filename] = strs

    with open(output_file, 'w', encoding='utf-8') as f:
        for filename, strs in all_strings.items():
            f.write(f"=== {filename} ===\n")
            for s in strs:
                f.write(f"{s}\n")
            f.write("\n")

    print(f"Extracted strings to {output_file}")


if __name__ == "__main__":
    main()
