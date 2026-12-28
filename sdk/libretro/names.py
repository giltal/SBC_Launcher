"""Full names of arcade games, "mslug=Metal Slug - Super Vehicle-001", from the source of the core that is built: so they are the sets it knows.
After scripts/gen-arcade-names.py of giltal/RetroArch-PI. build.py puts them into the app, host.c into the game folder's gamenames.txt."""
import os
import re
import unicodedata

STR = r'"((?:[^"\\]|\\.)*)"'
OPT = r"(?:NULL|" + STR + ")"
FBA = re.compile(r"struct\s+BurnDriver\w*\s+\w+\s*=\s*\{\s*" + STR + r"\s*," + (r"\s*" + OPT + r"\s*,") * 4 + r"\s*" + STR)     # short, parent, board, samples, year, name
MAME = re.compile(r"\bGAME[BCX]*\s*\(\s*[^,()]+,\s*(\w+)\s*,[^\"\n]*(?:\n[^\"\n]*)?" + STR + r"\s*,\s*" + STR)          # year, short, ..., maker, name
CATALOGUE = re.compile(r"\s*\((?:[A-Z]{3}-\d+[A-Z]?)(?:\s*/\s*[A-Z]{3}-\d+[A-Z]?)*\)")      # (NGM-2410): SNK's part numbers


def text(s):
    return s.split("\\0")[0].replace('\\"', '"').replace("\\\\", "\\").strip()


def files(root, ext):
    for folder, _, names in sorted(os.walk(root)):
        for n in sorted(names):
            if n.endswith(ext):
                with open(os.path.join(folder, n), "rb") as f:
                    b = f.read()
                try:
                    yield b.decode()
                except UnicodeDecodeError:
                    yield b.decode("latin-1")


def fba(d):
    out = {}
    for t in files(os.path.join(d, "svn-current", "trunk", "src", "burn", "drv"), ".cpp"):
        for m in FBA.finditer(t):
            out.setdefault(m[1], CATALOGUE.sub("", text(m[6])).strip())
    return out


def mame(d):
    out = {}
    for t in files(os.path.join(d, "src", "drivers"), ".c"):
        for m in MAME.finditer(t):
            out.setdefault(m[1], text(m[3]))
    return out


def table(kind, d):
    plain = lambda s: unicodedata.normalize("NFKD", s).encode("ascii", "ignore").decode()
    t = {k: plain(v) for k, v in dict(fba=fba, mame=mame)[kind](d).items() if k and plain(v)}
    if len(t) < 1000:
        raise SystemExit(f"names.py: only {len(t)} names found in {d}")
    return t
