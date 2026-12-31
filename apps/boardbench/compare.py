#!/usr/bin/env python3
"""Puts results of the board benchmark side by side, as a table for docs/BENCHMARKS.md.

  python apps/boardbench/compare.py                       all of apps/boardbench/results/*.json
  python apps/boardbench/compare.py a.json b.json         these
  python apps/boardbench/compare.py --write               into docs/BENCHMARKS.md, between its two marks
  python apps/boardbench/compare.py --same a.json b.json  two runs of one board: how far apart they are

A board writes its result to /sd/data/boardbench/<board>.json; fetch it with papp_dev.py get.
"""
import glob
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DOC = os.path.join(HERE, "..", "..", "docs", "BENCHMARKS.md")
BEGIN, END = "<!-- results: made by apps/boardbench/compare.py --write -->", "<!-- end of results -->"
ROWS = [("**Points** (Zero 3W = 100)", None), ("One core", "score.one"), ("All cores", "score.all"), ("Memory", "score.memory"), ("GPU", "score.gpu"),
        ("**Processor**", None), ("Clock of a fast core, measured, MHz", "cpu.fast.mhz"), ("Clock of a small core, MHz", "cpu.small.mhz"),
        ("CoreMark, one fast core", "cpu.fast.coremark"), ("CoreMark, one small core", "cpu.small.coremark"), ("CoreMark, all cores", "cpu.all.coremark"),
        ("Interpreter, one fast core, M instructions/s", "cpu.fast.interp"), ("Interpreter, one small core", "cpu.small.interp"), ("Interpreter, all cores", "cpu.all.interp"), ("Interpreter with jumps nobody can guess, one fast core, M instructions/s", "cpu.fast.jumps"),
        ("n-body, one fast core, M steps/s", "cpu.fast.nbody"), ("n-body, all cores", "cpu.all.nbody"), ("Vector unit, one fast core, GFLOPS", "cpu.fast.simd"), ("Vector unit, all cores", "cpu.all.simd"),
        ("**Memory**", None), ("Read, one fast core, GB/s", "mem.fast.read"), ("Write", "mem.fast.write"), ("Copy", "mem.fast.copy"), ("Copy, all cores", "mem.all.copy"),
        ("One access within 16 KB, ns", "cache.fast.ns.16"), ("within 256 KB", "cache.fast.ns.256"), ("within 1 MB", "cache.fast.ns.1024"), ("within 64 MB", "cache.fast.ns.65536"),
        ("**GPU**", None), ("Colour, blended, Mpixel/s", "gpu.fill"), ("Texture, blended, Mpixel/s", "gpu.texture"), ("Long shader, Mpixel/s", "gpu.shader"), ("Triangles, million/s", "gpu.triangles"),
        ("Draw calls, thousand/s", "gpu.calls"), ("New pictures from memory, MB/s", "gpu.upload"), ("A game's scene at 640x480, frames/s", "gpu.scene.480"), ("at 1280x720", "gpu.scene.720"), ("at 1920x1080", "gpu.scene.1080"),
        ("**Memory card** (the card's speed too)", None), ("Write, MB/s", "card.write"), ("Read, MB/s", "card.read"), ("4 KB reads a second", "card.random"),
        ("**All cores and the GPU busy for three minutes**", None), ("Processor keeps, %", "heat.cpu"), ("GPU keeps, %", "heat.gpu"), ("Hottest, C", "heat.to"), ("At the start, C", "start.temperature")]


def num(v):
    return "-" if not v or v <= 0 else f"{v:,.0f}" if v >= 100 else f"{v:.1f}" if v >= 10 else f"{v:.2f}"


def load(p):
    with open(p, encoding="utf-8") as f:
        j = json.load(f)
    if j.get("format") != 1:
        sys.exit(f"{p}: not a result this program knows")
    if str(j.get("version", "")).startswith("1.") or str(j.get("app", "")).startswith("1."):      # its "interpreter" ran what is called "jumps" since version 2
        r = j.get("results", j)
        for k in ("fast", "small", "all"):
            if f"cpu.{k}.interp" in r:
                r[f"cpu.{k}.jumps"] = r.pop(f"cpu.{k}.interp")
    return j


def cores(j):
    n = {k: sum(c["kind"] == k for c in j["cores"]) for k in ("fast", "small")}
    part = {"0xD0B": "A76", "0xD05": "A55", "0xD03": "A53", "0xD08": "A72"}
    name = {k: next((part.get(c["part"], c["part"]) for c in j["cores"] if c["kind"] == k), "") for k in n}
    return " + ".join(f"{n[k]}x {name[k]}" for k in n if n[k])


def table(js):
    versions = {j["version"].split(".")[0] for j in js}
    if len(versions) > 1:
        sys.exit("results of different main versions of the benchmark cannot be compared: " + ", ".join(sorted(versions)))
    o = ["| | " + " | ".join(j["model"] for j in js) + " |", "|---" * (len(js) + 1) + "|", "| Cores | " + " | ".join(map(cores, js)) + " |",
         "| Memory, MB for the system | " + " | ".join(str(j["memory_mb"]) for j in js) + " |", "| Measured | " + " | ".join(f"{j['date']}, {j['version']}" for j in js) + " |"]
    for name, key in ROWS:
        if key is None:
            o.append(f"| {name} |" + " |" * len(js))
        elif any(j["results"].get(key, 0) > 0 for j in js):
            o.append(f"| {name} | " + " | ".join(num(j["results"].get(key)) for j in js) + " |")
    return "\n".join(o)


def main(a):
    flags, files = [x for x in a if x.startswith("--")], [x for x in a if not x.startswith("--")]
    js = [load(p) for p in files or sorted(glob.glob(os.path.join(HERE, "results", "*.json")))]
    if not js:
        sys.exit("no results")
    if "--same" in flags:
        x, y = js[0]["results"], js[1]["results"]
        for k in x:
            if x[k] > 0 and y.get(k, 0) > 0:
                d = 100 * (y[k] / x[k] - 1)
                print(f"{k:26} {x[k]:12.4g} {y[k]:12.4g} {d:+6.1f} %" + ("  <--" if abs(d) > 5 else ""))
        return
    t = table(js)
    if "--write" in flags:
        with open(DOC, encoding="utf-8") as f:
            s = f.read()
        i, j = s.index(BEGIN) + len(BEGIN), s.index(END)
        with open(DOC, "w", encoding="utf-8", newline="\n") as f:
            f.write(s[:i] + "\n" + t + "\n" + s[j:])
    else:
        print(t)


if __name__ == "__main__":
    main(sys.argv[1:])
