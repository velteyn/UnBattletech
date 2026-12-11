# `fn207F_0163` live gate vectors (CGA boot, 2026-12-11)

Captured via MCP exec-bps (`049D`-entry `0x1903D`, `0163`-entry `0x1A123`,
`0163`-ret `0x1A196`) on a CGA (`w4FBA=0`) boot. Each pair: `cga_in_N.bin`
(32000 B decode output at `0x1DE9:0x244B` on `0163`-entry) + `cga_tables_N.bin`
(512 B: table0 @ render-seg `0x0000`, table1 @ `0x0100`) → `cga_out_M.bin`
(16000 B at `0x1DE9:0x244B` on `0163`-ret). Args all `(SI=DI=0x244B,
seg=0x1DE9, DL=0x50, CX=0x3E80)`.

Model: 200 windows × 80 bytes, even windows table0 / odd table1,
`out=(T[in[i]]<<4)|T[in[i+1]]`. Reproduces all 4 pairs byte-exact.
See `docs/engine/viewport.md` (loader chain section).
