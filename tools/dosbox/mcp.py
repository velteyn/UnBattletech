#!/usr/bin/env python3
"""Minimal client for DOSBox-X's in-process MCP server (raw TCP JSON-RPC).

CRITICAL DISCIPLINE (learned 2026-12-16): the server accepts connections
serially and serves ONE client at a time. Abandoned half-open connections
(curl probes, timed-out scripts) wedge it: later connects succeed at TCP
level but get no replies. Rules:
  - exactly one connection at a time per instance; always close() it.
  - never probe with curl (HTTP bytes hold the slot with no reply).
  - handshake: initialize -> notifications/initialized -> tools/list|call.

UNBTECH rig: 127.0.0.1:8387 (DiD's EF2000 rig is :8386 — hands off).
"""
from __future__ import annotations

import json
import socket

HOST, PORT = "127.0.0.1", 8387


class Mcp:
    def __init__(self, host: str = HOST, port: int = PORT, timeout: float = 30.0):
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.sock.settimeout(timeout)
        self.fp = self.sock.makefile("r")
        self._next = 1
        self.call_raw("initialize", {"protocolVersion": "2025-03-26",
                     "capabilities": {}, "clientInfo": {"name": "u", "version": "1"}})
        self.notify("notifications/initialized")

    def _send(self, obj: dict):
        self.sock.sendall((json.dumps(obj) + "\n").encode())

    def call_raw(self, method: str, params: dict | None = None):
        ident = self._next
        self._next += 1
        o: dict = {"jsonrpc": "2.0", "id": ident, "method": method}
        if params is not None:
            o["params"] = params
        self._send(o)
        while True:
            line = self.fp.readline()
            if not line:
                raise ConnectionError("mcp closed the connection")
            d = json.loads(line)
            if d.get("id") == ident:
                if "error" in d:
                    raise RuntimeError(d["error"])
                return d.get("result")

    def notify(self, method: str):
        self._send({"jsonrpc": "2.0", "method": method})

    def tools(self):
        return self.call_raw("tools/list", {}).get("tools", [])

    def call(self, name: str, args: dict | None = None):
        r = self.call_raw("tools/call", {"name": name, "arguments": args or {}})
        return r["content"][0]["text"]

    def close(self):
        try:
            self.fp.close()
        finally:
            self.sock.close()

    def __enter__(self):
        return self

    def __exit__(self, *a):
        self.close()
