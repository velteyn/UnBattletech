"""Credit watcher: snapshots PLAYER BALANCE + holdings + stock table + finance.

Usage:
    python3 watch.py once            # single snapshot to stdout
    python3 watch.py monitor [secs]  # sample every <secs> (default 60) until Ctrl-C,
                                     # logging to /mnt/data/opencode/watch.log

Every sample records the full money state so no movement can be misattributed
between player balance (D370) and stock holdings (D374/D378/D37C).
Game-state segment for this session: 0x2A0F (verified: credits match display).
"""
import sys
import time
import hashlib

import bt

SEG = 0x2A0F
LOG = "/mnt/data/opencode/watch.log"


def snapshot():
    def rd(off, ln):
        return bytes(bt.mem(SEG * 16 + off, ln))

    credits = int.from_bytes(rd(0xD370, 4), "little")
    holdings = [
        int.from_bytes(rd(0xD374 + i * 4, 4), "little") for i in range(3)
    ]
    table = rd(0xD390, 78)
    finance = rd(0xD55D, 16)
    wealth = credits + sum(holdings)
    return {
        "credits": credits,
        "holdings": holdings,
        "wealth": wealth,
        "table_md5": hashlib.md5(table).hexdigest()[:12],
        "finance": finance.hex(),
    }


def fmt(s):
    return (
        f"credits={s['credits']} holdings={s['holdings']} wealth={s['wealth']} "
        f"table={s['table_md5']} finance={s['finance']}"
    )


def main():
    if len(sys.argv) > 1 and sys.argv[1] == "monitor":
        secs = int(sys.argv[2]) if len(sys.argv) > 2 else 60
        prev = None
        with open(LOG, "a") as f:
            f.write("--- watch start ---\n")
            n = 0
            while True:
                try:
                    s = snapshot()
                except Exception as e:  # noqa: BLE001 - keep watching through blips
                    f.write(f"read-error: {e}\n")
                    f.flush()
                    time.sleep(secs)
                    continue
                line = f"t+{n * secs}s {fmt(s)}"
                if prev is not None:
                    d = {k: (s[k], prev[k]) for k in ("credits", "wealth")}
                    if isinstance(s["holdings"], list) and isinstance(prev["holdings"], list):
                        if s["holdings"] != prev["holdings"]:
                            line += f" HOLDINGS-MOVED {prev['holdings']}->{s['holdings']}"
                    if s["credits"] != prev["credits"]:
                        line += f" CREDITS-MOVED {prev['credits']}->{s['credits']}"
                    if s["table_md5"] != prev["table_md5"]:
                        line += " TABLE-CHANGED"
                    if s["finance"] != prev["finance"]:
                        line += " FINANCE-CHANGED"
                print(line, flush=True)
                f.write(line + "\n")
                f.flush()
                prev = s
                n += 1
                time.sleep(secs)
    else:
        print(fmt(snapshot()))


if __name__ == "__main__":
    main()
