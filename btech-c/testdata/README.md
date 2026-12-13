# btech-c/testdata — vendored live-reference binaries (read-only inputs)

- `font_live.bin` (2048 B): live EGA font glyph table, read 2026-12-14 via
  read-only HTTP range GETs (no pause/unpause, no writes, no keys) from the
  render segment at phys `0x284F1`
  (= seg `0x1DE9` + offset `0xA661`; seg resolved per boot as the world-map
  DS via `bt_read_ds`, this boot `0x1DE9` — never hardcode the physical
  address, the `0xA661` offset is the stable part).
  Layout: 256 entries x 8 B, MSB-first; entries `0x00-0x7F` are the IBM 8x8
  glyphs (771 nonzero bytes), entries `0x80-0xFF` are zeros (2CF7 expansion
  scratch, untouched on this boot). Source game EXE: UNBTECH.exe
  sha256 `e29007761fadd8679521d1fb1dc6b488f87c718ed8a4636cb4ffbe4bc4ed5306`.
  Independent byte-for-byte re-read verified before vendoring.
