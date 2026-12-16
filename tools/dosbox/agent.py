#!/usr/bin/env python3
"""Minimal client for DOSBox-X's debugger agent (JSON-RPC over unix socket).

Same envelope as DiD's agent_client.py, but request ids are prefixed with a
per-process token: the agent rejects reusing an id with a different payload
(REQUEST_ID_CONFLICT), and DiD's client restarts its counter at c1 in every
process. Use this (not DiD's) for the UNBTECH rig.

Socket: /mnt/data/opencode/dosbox-unbtech/dosbox-agent.sock
"""
from __future__ import annotations

import base64
import itertools
import json
import os
import socket
import sys

SOCK = "/mnt/data/opencode/dosbox-unbtech/dosbox-agent.sock"

TOKEN = f"p{os.getpid()}-{id(object()) % 100000}"


class Agent:
    def __init__(self, path: str = SOCK, timeout: float = 30.0):
        self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.sock.settimeout(timeout)
        self.sock.connect(path)
        self.buffer = b""
        self.ids = (f"{TOKEN}-{i}" for i in itertools.count(1))

    def call(self, method: str, params: dict | None = None) -> dict:
        ident = next(self.ids)
        request = {"jsonrpc": "2.0", "id": ident, "method": method}
        if params is not None:
            request["params"] = params
        self.sock.sendall((json.dumps(request) + "\n").encode())
        while True:
            while b"\n" not in self.buffer:
                chunk = self.sock.recv(65536)
                if not chunk:
                    raise ConnectionError("agent closed the connection")
                self.buffer += chunk
            line, self.buffer = self.buffer.split(b"\n", 1)
            if not line.strip():
                continue
            message = json.loads(line)
            if message.get("id") != ident:
                continue
            if "error" in message:
                raise RuntimeError(message["error"])
            return message.get("result", {})

    # -- convenience (mirrors DiD's client) --
    def pause(self, ses="ses-1"):
        r = self.call("execution.pause", {"session_id": ses})
        op = r.get("operation_id")
        if op:
            try:
                self.call("execution.wait", {"session_id": ses,
                          "operation_id": op, "timeout_ms": 15000})
            except RuntimeError:
                pass
        return r

    def cont(self, ses="ses-1"):
        return self.call("execution.continue", {"session_id": ses})

    def regs(self, ses="ses-1"):
        return self.call("state.get_registers", {"session_id": ses})

    def read_linear(self, ses, offset, length) -> bytes:
        r = self.call("memory.read", {"session_id": ses,
                      "address": {"space": "linear", "offset": f"0x{offset:08x}"},
                      "length": length})
        return base64.b64decode(r["data_base64"])

    def read_seg(self, ses, seg, off, length) -> bytes:
        r = self.call("memory.read", {"session_id": ses,
                      "address": {"space": "segmented", "segment": f"0x{seg:04x}",
                                 "offset": f"0x{off:08x}"}, "length": length})
        return base64.b64decode(r["data_base64"])


if __name__ == "__main__":
    a = Agent()
    print(json.dumps(a.call("agent.capabilities"))[:200])
