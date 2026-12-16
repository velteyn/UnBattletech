#!/usr/bin/env python3
"""Stdio MCP bridge for the UNBTECH DOSBox-X rig (:8387 + agent socket).

Exposes DOSBox-X's 14 in-process MCP tools plus debugger-agent tools
(prefixed dbg_*) as ONE MCP server over stdio, for opencode `mcp.servers`
(`type: local`). Companion to agent.py / mcp.py (same protocols).

Rules (learned 2026-12-16):
  - DOSBox-X serves ONE TCP client at a time: this bridge holds a single
    persistent connection; never run direct mcp.py scripts concurrently.
  - stdio discipline: JSON-RPC lines on stdin, responses on stdout, logs on
    stderr ONLY. Unknown methods (incl. server/discover probes) get a
    Method-Not-Found error, never silence (or opencode hangs in startup).
  - No emulator launch: the rig is managed by hand; error out if :8387 down.

opencode.json entry (V1-compatible shape, mirrors existing entries):
  "dosbox-unbtech": {"type": "local",
    "command": ["python3", "tools/dosbox/bridge.py"],
    "protocol": "legacy"}
"""
from __future__ import annotations

import json
import os
import socket
import sys

HOST, PORT = "127.0.0.1", 8387
SOCK_PATH = "/mnt/data/opencode/dosbox-unbtech/dosbox-agent.sock"
PROTOCOL_VERSION = "2024-11-05"

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from agent import Agent  # noqa: E402  (unique ids per process; bridge = 1 proc)


def log(*a):
    print(*a, file=sys.stderr, flush=True)


class Tcp:
    """Single persistent JSON-RPC connection to DOSBox-X MCP."""

    def __init__(self, host=HOST, port=PORT, timeout=30.0):
        self.addr = (host, port)
        self.timeout = timeout
        self.sock = None
        self.fp = None
        self._next = 1000

    def _connect(self):
        if self.sock is not None:
            return
        last = None
        for _ in range(3):
            try:
                self.sock = socket.create_connection(self.addr, timeout=self.timeout)
                self.sock.settimeout(self.timeout)
                self.fp = self.sock.makefile("r")
                self._raw({"jsonrpc": "2.0", "id": 0, "method": "initialize",
                            "params": {"protocolVersion": "2024-11-05",
                                       "capabilities": {},
                                       "clientInfo": {"name": "bridge", "version": "1"}}})
                self._send({"jsonrpc": "2.0", "method": "notifications/initialized"})
                return
            except OSError as e:
                last = e
                self._drop()
        raise ConnectionError(f"nothing listening on {self.addr}: {last}")

    def _drop(self):
        try:
            if self.sock is not None:
                self.sock.close()
        finally:
            self.sock = None
            self.fp = None

    def _send(self, obj):
        assert self.sock is not None
        self.sock.sendall((json.dumps(obj) + "\n").encode())

    def _raw(self, obj):
        want = obj.get("id")
        self._send(obj)
        assert self.fp is not None
        while True:
            line = self.fp.readline()
            if not line:
                raise ConnectionError("mcp closed the connection")
            try:
                d = json.loads(line)
            except json.JSONDecodeError:
                continue
            if d.get("id") == want:
                if "error" in d:
                    raise RuntimeError(d["error"])
                return d.get("result")

    def call(self, method, params=None):
        try:
            self._connect()
            ident = self._next
            self._next += 1
            o = {"jsonrpc": "2.0", "id": ident, "method": method}
            if params is not None:
                o["params"] = params
            return self._raw(o)
        except (OSError, ConnectionError, RuntimeError):
            self._drop()
            raise


tcp = Tcp()
agent = None
agent_ses = None


def get_agent():
    global agent, agent_ses
    if agent is None:
        globals()["agent"] = Agent(SOCK_PATH)
    try:
        if agent_ses is None:
            agent_ses = agent.call("session.attach", {})["session_id"]
        else:
            agent.call("session.status", {"session_id": agent_ses})
    except RuntimeError:
        agent_ses = agent.call("session.attach", {})["session_id"]
    return agent, agent_ses


DBG_TOOLS = [
    {"name": "dbg_registers", "description": "Read guest registers (general/segments/control) via the debugger agent. Pause first.",
     "inputSchema": {"type": "object", "properties": {}}},
    {"name": "dbg_mem_read", "description": "Read guest memory (hex). space: linear|segmented|physical. Max 4096 bytes per call.",
     "inputSchema": {"type": "object", "properties": {
         "space": {"type": "string"}, "segment": {"type": "string"},
         "offset": {"type": "string"}, "length": {"type": "integer"}}, "required": ["space", "offset"]}},
    {"name": "dbg_mem_write", "description": "Write guest memory (hex byte string).",
     "inputSchema": {"type": "object", "properties": {
         "space": {"type": "string"}, "segment": {"type": "string"},
         "offset": {"type": "string"}, "bytes": {"type": "string"}}, "required": ["space", "offset", "bytes"]}},
    {"name": "dbg_break_exec", "description": "Set an execution breakpoint (guest CS:IP). Stops the guest on the next fetch. Pause first (dbg_pause).",
     "inputSchema": {"type": "object", "properties": {
         "offset": {"type": "string"}, "segment": {"type": "string"},
         "once": {"type": "boolean"}}, "required": ["offset"]}},
    {"name": "dbg_break_list", "description": "List active breakpoints. Pause first (dbg_pause) — the agent refuses while running.",
     "inputSchema": {"type": "object", "properties": {}}},
    {"name": "dbg_break_clear", "description": "Delete one breakpoint by id, or all when omitted.",
     "inputSchema": {"type": "object", "properties": {"id": {"type": "string"}}}},
    {"name": "dbg_watch", "description": "Set a memory-change watchpoint on a linear address (e.g. a stack cell). Traps with the writer's CS:IP. Use once:false + dbg_continue to log a write sequence.",
     "inputSchema": {"type": "object", "properties": {
         "offset": {"type": "string", "description": "Linear address, hex"},
         "once": {"type": "boolean"}}, "required": ["offset"]}},
    {"name": "dbg_pause", "description": "Pause the guest.",
     "inputSchema": {"type": "object", "properties": {}}},
    {"name": "dbg_continue", "description": "Resume the guest until the next breakpoint.",
     "inputSchema": {"type": "object", "properties": {}}},
]


def handle_dbg(name, args):
    a, ses = get_agent()
    if name == "dbg_registers":
        return a.regs(ses)
    if name == "dbg_mem_read":
        space = args.get("space", "linear")
        seg = args.get("segment", "0x0")
        off = args.get("offset", "0x0")
        n = min(int(args.get("length", 64)), 4096)
        if space == "segmented":
            data = a.read_seg(ses, int(seg, 16), int(off, 16), n)
        else:
            data = a.read_linear(ses, int(off, 16), n)
        return {"space": space, "segment": seg, "offset": off, "hex": data.hex()}
    if name == "dbg_mem_write":
        raise RuntimeError("dbg_mem_write not yet implemented (use agent.py directly)")
    if name == "dbg_break_exec":
        seg = args.get("segment")
        if seg is None:
            seg = a.regs(ses).get("segments", {}).get("cs", "0x0")
        return a.call("breakpoints.create", {"session_id": ses, "kind": "execution",
            "address": {"space": "segmented", "segment": f"0x{int(seg,16):04x}",
                        "offset": f"0x{int(args['offset'],16):08x}"},
            "once": bool(args.get("once", False))})
    if name == "dbg_break_list":
        return a.call("breakpoints.list", {"session_id": ses})
    if name == "dbg_break_clear":
        if args.get("id"):
            return a.call("breakpoints.delete", {"session_id": ses, "breakpoint_id": args["id"]})
        listing = a.call("breakpoints.list", {"session_id": ses})
        out = []
        for b in listing.get("breakpoints", []):
            bid = b.get("id") or b.get("breakpoint_id")
            if bid:
                out.append(a.call("breakpoints.delete", {"session_id": ses, "breakpoint_id": bid}))
        return {"cleared": len(out)}
    if name == "dbg_pause":
        return a.pause(ses)
    if name == "dbg_continue":
        return a.cont(ses)
    if name == "dbg_watch":
        return a.call("breakpoints.create", {"session_id": ses, "kind": "memory_change",
            "address": {"space": "linear", "offset": f"0x{int(args['offset'],16):08x}"},
            "once": bool(args.get("once", False))})
    raise RuntimeError(f"unknown dbg tool: {name}")


def respond(ident, result):
    sys.stdout.write(json.dumps({"jsonrpc": "2.0", "id": ident, "result": result}) + "\n")
    sys.stdout.flush()


def respond_error(ident, code, message):
    if ident is None:
        return
    sys.stdout.write(json.dumps({"jsonrpc": "2.0", "id": ident,
        "error": {"code": code, "message": message}}) + "\n")
    sys.stdout.flush()


def main():
    cached_tools = None
    for raw in sys.stdin:
        raw = raw.strip()
        if not raw:
            continue
        try:
            msg = json.loads(raw)
        except json.JSONDecodeError:
            continue
        method = msg.get("method")
        ident = msg.get("id")
        params = msg.get("params") or {}
        try:
            if method == "initialize":
                respond(ident, {"protocolVersion": PROTOCOL_VERSION,
                    "capabilities": {"tools": {}},
                    "serverInfo": {"name": "dosbox-unbtech", "version": "1.0.0"},
                    "instructions": "DOSBox-X UNBTECH rig (:8387). Dosbox screen/input/memory/trace tools plus dbg_* debugger-agent tools (breakpoints, registers, memory)."})
            elif method in ("notifications/initialized", "initialized"):
                pass  # notification: no reply
            elif method == "ping":
                respond(ident, {})
            elif method == "tools/list":
                if cached_tools is None:
                    base = tcp.call("tools/list", {}) or {}
                    cached_tools = base.get("tools", []) + DBG_TOOLS
                respond(ident, {"tools": cached_tools})
            elif method == "tools/call":
                tname = (params.get("name") or "")
                targs = params.get("arguments") or {}
                try:
                    if tname.startswith("dbg_"):
                        payload = handle_dbg(tname, targs)
                    else:
                        payload = tcp.call("tools/call", {"name": tname, "arguments": targs})
                        # dosbox returns {content:[{text}],isError} already; unwrap one level
                    if isinstance(payload, dict) and "content" in payload:
                        respond(ident, payload)
                    else:
                        respond(ident, {"content": [{"type": "text", "text": json.dumps(payload)}],
                                            "isError": False})
                except Exception as e:  # noqa: BLE001
                    respond(ident, {"content": [{"type": "text", "text": f"{type(e).__name__}: {e}"}],
                                        "isError": True})
            elif ident is not None:
                respond_error(ident, -32601, f"method not found: {method}")
        except (OSError, ConnectionError, RuntimeError) as e:
            respond_error(ident, -32000, f"{type(e).__name__}: {e}")
    log("bridge: stdin closed, exiting")


if __name__ == "__main__":
    main()
