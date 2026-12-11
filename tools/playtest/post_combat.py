#!/usr/bin/env python3
"""Post-combat wrap-up check: traitor flags, credits delta, encounter mask.
Usage: python3 tools/playtest/post_combat.py [credits_before]
"""
import http.client
import json
import sys

BASE = 0x2A0F0


def api_get(addr, length):
    c = http.client.HTTPConnection("localhost", 20000, timeout=15)
    c.request("GET", f"/api/memory/{addr}/range/{length}")
    return json.loads(c.getresponse().read()).get("values", [])


def u16(lo, hi):
    return lo | (hi << 8)


state = api_get(BASE + 0xD330, 4)
creds = api_get(BASE + 0xD370, 4)
credit_val = creds[0] | (creds[1] << 8) | (creds[2] << 16) | (creds[3] << 24)
print(f"D330(encounter mask) = 0x{state[0]:02X}")
print(f"D331(traitor slot)  = 0x{state[1]:02X}")
print(f"D332(traitor armed)  = 0x{state[2]:02X}")
print(f"D333(traitor latch)  = 0x{state[3]:02X}")
print(f"credits             = {credit_val}")
if len(sys.argv) > 1:
    print(f"credits delta       = {credit_val - int(sys.argv[1])} (was {sys.argv[1]})")
flags = api_get(BASE + 0xD450, 2)
print(f"D450/D451           = {flags}")
