#!/usr/bin/env python3
"""profile.py <profile.txt> <the .papp built with EMU_DEBUG=1> [libraries with symbols ...]: per thread, the functions that the
time went to. For a function of the C library also who called it."""
import bisect
import collections
import subprocess
import sys


def out(*c):
    return subprocess.run(c, capture_output=True, text=True).stdout.splitlines()


class Lib:
    def __init__(self, path):
        self.seg = [(int(p[2], 16), int(p[1], 16)) for p in (x.split() for x in out("readelf", "-lW", path)) if p[:1] == ["LOAD"]]
        sym = {(int(p[0], 16), " ".join(p[2:])) for o in ([], ["-D"]) for p in (x.split() for x in out("nm", "-C", *o, path)) if len(p) > 2 and p[1] in "tTwWiu"}
        self.sym = sorted(sym)
        self.at = [s[0] for s in self.sym]

    def name(self, o):
        v = next((o - fo + va for va, fo in reversed(self.seg) if fo <= o), o)
        return self.sym[max(0, bisect.bisect_right(self.at, v) - 1)][1][:90]


libs = {p.rsplit("/", 1)[-1]: Lib(p) for p in sys.argv[2:]}
maps, looks = [], []
for ln in open(sys.argv[1], errors="replace"):
    w = ln.split(None, 5)
    if not w:
        continue
    if w[0] == "@":
        looks.append((int(w[1], 16), int(w[2], 16), " ".join(w[3:]).strip()))
    else:
        a, b = (int(x, 16) for x in w[0].split("-"))
        maps.append((a, b, int(w[2], 16), w[5].strip().rsplit("/", 1)[-1] if len(w) > 5 else "generated code"))


def where(pc):
    for a, b, off, f in maps:
        if a <= pc < b:
            return f, (libs[f].name(pc - a + off) if f in libs else "")
    return "kernel or other", ""


n = collections.defaultdict(collections.Counter)
for pc, lr, who in looks:
    f, s = where(pc)
    t = f"[{f}] {s}"
    if f.startswith("libc."):
        t += " < [%s] %s" % where(lr - 4)
    n[who][t] += 1
for who, c in sorted(n.items(), key=lambda x: -sum(x[1].values())):
    t = sum(c.values())
    print(f"{who}: {t * 100 / len(looks):.0f}% of all")
    for f, k in c.most_common(28):
        if k * 200 >= t:
            print(f"  {k * 100 / t:5.1f}%  {f}")
