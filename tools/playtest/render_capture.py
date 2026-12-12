#!/usr/bin/env python3
"""Emulator-side visual rendering capture harness (btech-c PLAN.md Phase B0).

Captures the original game's composition chain from the live Spice86
emulator for later C-renderer comparison (Phase B `render_diff.py`).

Transports (same pattern as bt.py / shot_png.py):
  * MCP  -> http://localhost:8086/mcp/  (bt_read_memory, bt_screenshot,
    bt_read_palette, bt_read_registers, bt_read_video_mode)
  * HTTP -> http://localhost:20000       (pause/unpause/status + fallback
    raw memory reads via GET /api/memory/{phys}/range/{len})

Read-only w.r.t. the game: no memory writes, no key injection. The only
state change is a brief pause around each dump (quiescent capture); the
pre-capture paused state is restored afterwards.

Usage:
    python3 render_capture.py capture <name>
    python3 render_capture.py selfcheck [prefix] [gap_secs]
    python3 render_capture.py validate <name>
    python3 render_capture.py help

Commands:
  capture   dump one scene to /mnt/data/opencode/renders/<name>/ + manifest.json
  selfcheck capture twice <gap_secs> apart (default 60) with zero inputs in
            between; exit 0 + 'agree IDENTICAL' iff staging+AC00 are
            byte-identical, else exit 1 naming the differing region.
  validate  recompute FNVs from the files in /mnt/data/opencode/renders/<name>/
            and compare against manifest.json; mismatch -> exit 1.

Regions dumped per scene (fixed composition chain):
  staging  seg 0x1DE9 off 0x244B len 32000  render-seg staging buffer
  ac00     seg 0x1DE9 off 0xAC00 len  8192  1bpp composition plane
  a000     seg 0xA000 off 0x0000 len 32768  commit area (first half of the
           mode-13h frame; the screenshot image below reads the full 64000)
  screenshot: bt_screenshot ASCII art + full 320x200 framebuffer image
           (screenshot.ppm always via stdlib; screenshot.png too if PIL is
           importable) rendered with the live DAC palette from
           bt_read_palette (grayscale fallback if unavailable).

Scene-staging protocol (for Phase B1+; this file only captures whatever is
currently on screen -- staging a scene means driving the game there first
with bt.py keys, then calling capture):
  order (dependency order per PLAN.md Phase B):
    1. text screen  (quiz/protection; simplest, exercises font path
       1E56:03F5; static text -> strictest compare)
    2. title art    (static full-frame art)
    3. world map + border strip + left panel (map tiles + BTBORDER + ANM idle)
    4. building interior + ANM frame (1000:AC12; O0-O16 frame counts pinned:
       19,15,30,13,14,9,32,7,4,13,6,7,12,4,10,7,8)
    5. combat map + units + beams/missiles (per-frame projectiles)
    6. shops / UI overlays (text over panels)
  what to dump per scene: always the full chain (staging + AC00 + A000 +
    screenshot + manifest). Record the staging recipe (keys sent, BLD file,
    tile, ANM index/frame if applicable) in the run log so the C side can
    reproduce the scene; the manifest carries video mode + cpu paused state.
  tolerance policy:
    * chunky buffers (staging, AC00, A000): byte-exact, FNV-1a compared.
    * screenshots: EGA-exact colors (live DAC palette applied; no gamma or
      scaling blur -- NEAREST only). Compare per-pixel after palette
      normalization.
    * fuzzy compare ONLY for blink/animation phases: cursor blink, ANM
      playback frames, combat projectile frames, per-frame (non-commit)
      artifacts. Quiescent scenes (text, title, static map, shop) must be
      byte-identical across re-captures; animated scenes compare against a
      pinned frame or mask the animated rect.
"""

import http.client
import json
import os
import sys
import time

MCP_HOST, MCP_PORT = "localhost", 8086
API_HOST, API_PORT = "localhost", 20000

RENDER_DIR = "/mnt/data/opencode/renders"

# (seg, off, len, filename) -- the fixed composition chain.
REGIONS = (
    ("staging", 0x1DE9, 0x244B, 32000, "staging.bin"),
    ("ac00", 0x1DE9, 0xAC00, 8192, "ac00.bin"),
    ("a000", 0xA000, 0x0000, 32768, "a000.bin"),
)

FRAME_W, FRAME_H = 320, 200
FRAME_LEN = FRAME_W * FRAME_H  # full mode-13h frame for the screenshot image
MCP_CHUNK = 16384  # bt_read_memory allows up to 65536; stay well under it


# --- transports ---------------------------------------------------------------
def mcp(name, args=None, timeout=60):
    c = http.client.HTTPConnection(MCP_HOST, MCP_PORT, timeout=timeout)
    body = json.dumps({"jsonrpc": "2.0", "id": 1, "method": "tools/call",
                       "params": {"name": name, "arguments": args or {}}})
    c.request("POST", "/mcp/", body=body,
              headers={"Content-Type": "application/json",
                       "Accept": "application/json, text/event-stream"})
    raw = c.getresponse().read().decode()
    for line in raw.splitlines():
        if line.startswith("data:"):
            return json.loads(line[5:])
    raise RuntimeError("no SSE data frame in MCP response for %s" % name)


def _mcp_structured(name, args=None):
    payload = mcp(name, args)
    res = payload.get("result", {})
    sc = res.get("structuredContent")
    return sc if sc is not None else res


def api_get_memory(phys, length):
    """Raw read via HTTP :20000 (fallback when MCP bt_read_memory errors)."""
    c = http.client.HTTPConnection(API_HOST, API_PORT, timeout=60)
    c.request("GET", "/api/memory/%d/range/%d" % (phys, length))
    return bytes(json.loads(c.getresponse().read().decode()).get("values", []))


def api_status():
    c = http.client.HTTPConnection(API_HOST, API_PORT, timeout=10)
    c.request("GET", "/api/status")
    return json.loads(c.getresponse().read().decode())


def api_pause():
    c = http.client.HTTPConnection(API_HOST, API_PORT, timeout=10)
    c.request("POST", "/api/status/pause", body="{}",
              headers={"Content-Type": "application/json"})
    c.getresponse().read()


def api_unpause():
    c = http.client.HTTPConnection(API_HOST, API_PORT, timeout=10)
    c.request("POST", "/api/status/unpause", body="{}",
              headers={"Content-Type": "application/json"})
    c.getresponse().read()


# --- primitives ---------------------------------------------------------------
def fnv1a(data):
    """32-bit FNV-1a hash (binary-verified canonical: '' -> 0x811c9dc5)."""
    h = 0x811C9DC5
    for b in data:
        h ^= b
        h = (h * 0x01000193) & 0xFFFFFFFF
    return h


def dump_region(seg, off, ln):
    """Read ln bytes at segment:offset via MCP bt_read_memory.

    phys = (seg << 4) + off; read in MCP_CHUNK pieces and concatenate.
    Falls back to HTTP :20000 range reads if an MCP chunk errors
    (bt_read_memory is known-flaky per docs/tools/spice86-mcp.md); the
    transport used is returned alongside the bytes.
    Returns (bytes, transport) where transport is 'mcp' or 'mcp+http'.
    """
    phys = (seg << 4) + off
    out = bytearray()
    fell_back = False
    for base in range(0, ln, MCP_CHUNK):
        n = min(MCP_CHUNK, ln - base)
        try:
            sc = _mcp_structured("bt_read_memory",
                                 {"address": phys + base, "length": n})
            out += bytes.fromhex(sc["Hex"])
        except Exception:
            out += api_get_memory(phys + base, n)
            fell_back = True
    if len(out) != ln:
        raise RuntimeError("short read seg=%04x off=%04x: want %d got %d"
                           % (seg, off, ln, len(out)))
    return bytes(out), ("mcp+http" if fell_back else "mcp")


def read_palette():
    """Live VGA DAC palette as 256 (r,g,b) 0-255 triples, or None."""
    try:
        sc = _mcp_structured("bt_read_palette")
    except Exception:
        return None
    if isinstance(sc, dict) and not sc.get("Available", True):
        return None
    entries = sc["Entries"] if isinstance(sc, dict) else sc
    pal = [((r * 255) // 63, (g * 255) // 63, (b * 255) // 63)
           for (r, g, b) in entries[:256]]
    while len(pal) < 256:
        pal.append((0, 0, 0))
    return pal


def take_screenshot():
    """bt_screenshot structured content (VideoMode, AsciiArt, Dimensions)."""
    return _mcp_structured("bt_screenshot")


def write_ppm(path, frame, pal):
    """Write a 320x200 binary PPM (P6) from framebuffer bytes + palette."""
    if pal is None:
        rgb = [(b, b, b) for b in frame]
    else:
        rgb = [pal[b] for b in frame]
    with open(path, "wb") as f:
        f.write(("P6\n%d %d\n255\n" % (FRAME_W, FRAME_H)).encode("ascii"))
        f.write(bytes(b for px in rgb for b in px))


# --- capture ------------------------------------------------------------------
def _safe_name(name):
    if not name or any(ch not in "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-"
                       for ch in name):
        raise ValueError("bad scene name %r (use [A-Za-z0-9_-]+)" % (name,))
    return name


def capture_scene(name):
    """Dump the composition chain + screenshot + manifest.json. Returns dir."""
    name = _safe_name(name)
    dest = os.path.join(RENDER_DIR, name)
    os.makedirs(dest, exist_ok=True)

    before = api_status()
    was_paused = bool(before.get("isPaused"))
    if not was_paused:
        api_pause()
        time.sleep(0.05)
    try:
        blobs = {}
        transports = {}
        for rname, seg, off, ln, fn in REGIONS:
            data, transport = dump_region(seg, off, ln)
            blobs[rname] = data
            transports[rname] = transport
            with open(os.path.join(dest, fn), "wb") as f:
                f.write(data)

        shot = take_screenshot()
        with open(os.path.join(dest, "screenshot_ascii.txt"), "w") as f:
            f.write(str(shot.get("AsciiArt", "")))

        # Full-frame image: fixed A000:0 64000-byte read + live DAC palette.
        frame, _ = dump_region(0xA000, 0x0000, FRAME_LEN)
        pal = read_palette()
        write_ppm(os.path.join(dest, "screenshot.ppm"), frame, pal)
        png_name = None
        try:
            from PIL import Image  # optional; stdlib PPM is the artifact
            img = Image.new("RGB", (FRAME_W, FRAME_H))
            img.putdata([pal[b] if pal else (b, b, b) for b in frame])
            img.resize((FRAME_W * 2, FRAME_H * 2), Image.NEAREST)\
               .save(os.path.join(dest, "screenshot.png"))
            png_name = "screenshot.png"
        except ImportError:
            png_name = None

        try:
            regs = _mcp_structured("bt_read_registers")
            cs_ip = "%04X:%04X" % (regs["Segments"]["CS"],
                                   regs.get("IP", 0))
        except Exception:
            cs_ip = "unknown"
        try:
            mode = _mcp_structured("bt_read_video_mode").get("Mode")
        except Exception:
            mode = None

        manifest = {
            "scene": name,
            "timestamp": time.strftime("%Y-%m-%dT%H:%M:%S"),
            "video_mode": mode,
            "cs_ip": cs_ip,
            "paused": {"was_paused": was_paused,
                       "paused_for_capture": True,
                       "restored_to_paused": was_paused},
            "regions": {
                rname: {"seg": "0x%04X" % seg, "off": "0x%04X" % off,
                        "len": ln, "file": fn,
                        "fnv1a": "%08x" % fnv1a(blobs[rname]),
                        "transport": transports[rname]}
                for (rname, seg, off, ln, fn) in REGIONS
            },
            "screenshot_ascii": "screenshot_ascii.txt",
            "screenshot_ppm": "screenshot.ppm",
            "screenshot_png": png_name,
            "frame_fbnv1a": "%08x" % fnv1a(frame),
        }
        with open(os.path.join(dest, "manifest.json"), "w") as f:
            json.dump(manifest, f, indent=2)
    finally:
        if not was_paused:
            api_unpause()
        # else: leave paused -- the session was paused mid-game on entry.
    print("captured %s" % dest)
    return dest


# --- gates --------------------------------------------------------------------
def validate_scene(name):
    """Recompute FNVs from files on disk; mismatch -> exit 1."""
    name = _safe_name(name)
    dest = os.path.join(RENDER_DIR, name)
    manifest = json.load(open(os.path.join(dest, "manifest.json")))
    ok = True
    for rname, spec in manifest["regions"].items():
        data = open(os.path.join(dest, spec["file"]), "rb").read()
        if len(data) != spec["len"]:
            print("MISMATCH %s: length %d != manifest %d"
                  % (rname, len(data), spec["len"]))
            ok = False
            continue
        got = "%08x" % fnv1a(data)
        if got != spec["fnv1a"]:
            print("MISMATCH %s: fnv %s != manifest %s"
                  % (rname, got, spec["fnv1a"]))
            ok = False
    if ok:
        print("manifest OK %s" % name)
        return 0
    return 1


def selfcheck(prefix="selfcheck", gap=60):
    """Capture twice <gap>s apart with zero inputs; gate on staging+AC00."""
    a = capture_scene("%s_a" % prefix)
    time.sleep(gap)
    b = capture_scene("%s_b" % prefix)
    diffs = []
    for fn in ("staging.bin", "ac00.bin"):
        da = open(os.path.join(a, fn), "rb").read()
        db = open(os.path.join(b, fn), "rb").read()
        if da != db:
            diffs.append(fn.split(".")[0])
    # A000/screenshot reported for information only (blink/animation can
    # legitimately move there); the gate is staging+AC00.
    notes = []
    for fn in ("a000.bin",):
        da = open(os.path.join(a, fn), "rb").read()
        db = open(os.path.join(b, fn), "rb").read()
        if da != db:
            notes.append("note %s differs (non-gating)" % fn.split(".")[0])
    if diffs:
        print("DIFF region(s): %s" % ",".join(diffs))
        for n in notes:
            print(n)
        return 1
    print("agree IDENTICAL")
    for n in notes:
        print(n)
    return 0


def main(argv):
    if not argv or argv[0] in ("help", "-h", "--help"):
        print(__doc__)
        return 0
    cmd = argv[0]
    if cmd == "capture" and len(argv) == 2:
        capture_scene(argv[1])
        return 0
    if cmd == "selfcheck":
        prefix = argv[1] if len(argv) > 1 else "selfcheck"
        gap = int(argv[2]) if len(argv) > 2 else 60
        return selfcheck(prefix, gap)
    if cmd == "validate" and len(argv) == 2:
        return validate_scene(argv[1])
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
