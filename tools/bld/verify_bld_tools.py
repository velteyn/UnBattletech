#!/usr/bin/env python3
"""Programmatic verification for the rebuilt BLD tools and generated artifacts.

Checks (default paths relative to repo root):
  * every original/bld/*.BLD has a corresponding json/<NAME>.json
  * JSON header is truthful: 2-byte prefix, payload_len matches, no fake
    plaintext signature/content-type fields, no rawmeta blocks
  * blocks are contiguous from payload offset 0 and cover every raw payload byte
  * json_to_bld(json) reproduces the original raw bytes byte-for-byte (26/26)
  * docs/story/STORY_TEXT.txt has clean opening lines/spellings and no known
    old double-map/dropped-byte garble markers

Exit code 0 only if every check passes.
"""
import glob
import importlib.util
import json
import os
import sys


HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))


def load_module(name, filename):
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, filename))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def main():
    converter = load_module('bld_json_converter', 'bld_json_converter.py')
    bld_dir = os.path.join(ROOT, 'original', 'bld')
    json_dir = os.path.join(ROOT, 'json')
    story_path = os.path.join(ROOT, 'docs', 'story', 'STORY_TEXT.txt')

    bld_files = sorted(glob.glob(os.path.join(bld_dir, '*.BLD')))
    if not bld_files:
        print(f'FAIL: no BLD files under {bld_dir}')
        return 1

    failures = []
    passed = 0
    for fpath in bld_files:
        fname = os.path.basename(fpath)
        raw = open(fpath, 'rb').read()
        jpath = os.path.join(json_dir, fname + '.json')
        if not os.path.exists(jpath):
            failures.append(f'{fname}: missing {jpath}')
            continue
        with open(jpath) as f:
            data = json.load(f)

        plen = raw[0] | (raw[1] << 8)
        if data.get('raw_size') != len(raw):
            failures.append(f'{fname}: raw_size mismatch')
        if data.get('payload_len') != plen:
            failures.append(f'{fname}: payload_len mismatch')
        if data.get('prefix_hex') != raw[:2].hex():
            failures.append(f'{fname}: prefix_hex mismatch')
        header = data.get('header', {})
        if header.get('has_plaintext_header') is not False:
            failures.append(f'{fname}: header.has_plaintext_header not false')
        for fake in ('file_type', 'paragraphs', 'signature', 'content_type',
                     'content_type_name', 'subtype'):
            if fake in header:
                failures.append(f'{fname}: stale fake header field {fake}')

        off = 0
        for block in data['blocks']:
            if block.get('type') == 'rawmeta':
                failures.append(f'{fname}: stale rawmeta block at {block.get("offset")}')
            if block.get('offset') != off:
                failures.append(f'{fname}: non-contiguous block offset {block.get("offset")} != {off}')
                break
            b = bytes.fromhex(block['bytes'])
            if len(b) != block.get('size'):
                failures.append(f'{fname}: block size mismatch at {off}')
                break
            off += len(b)
        if off != len(raw) - 2:
            failures.append(f'{fname}: blocks cover {off} payload bytes, expected {len(raw) - 2}')

        reconstructed = converter.json_to_bld(data)
        if reconstructed != raw:
            failures.append(f'{fname}: JSON->BLD bytes differ')

        # In-memory parser roundtrip too.
        parser = converter.BldParser(raw)
        parser.parse()
        if converter.json_to_bld(parser.to_dict()) != raw:
            failures.append(f'{fname}: in-memory BldParser roundtrip differs')
        passed += 1

    story_ok = False
    if os.path.exists(story_path):
        story = open(story_path, encoding='utf-8').read()
        required = [
            'You are in the cadet barracks.',
            'Welcome to the Arena',
            'equipment', 'quite', 'request', 'question',
        ]
        missing = [s for s in required if s not in story]
        stale = [s for s in ('gswipmgnt', 'eouipment', 'ouite', 'reouest') if s in story]
        if missing:
            failures.append(f'STORY_TEXT missing required strings: {missing}')
        if stale:
            failures.append(f'STORY_TEXT still contains stale garble: {stale}')
        story_ok = not missing and not stale
    else:
        failures.append('STORY_TEXT.txt missing')

    print(f'BLD round-trip: {passed}/{len(bld_files)} files byte-identical')
    print(f'STORY_TEXT checks: {"OK" if story_ok else "FAIL"}')
    if failures:
        print(f'FAILURES ({len(failures)}):')
        for msg in failures:
            print('  -', msg)
        return 1
    print('ALL CHECKS PASSED')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
