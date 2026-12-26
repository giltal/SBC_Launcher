#!/usr/bin/env python3
"""Checks a .papp for the SBC Launcher before it goes to a board: is it an app, for the right processor,
and will everything it needs be there?
  papp_check.py app.papp ... [--arch arm64|x86_64|any] [--quiet]
Exit code 0 = fine (warnings allowed), 1 = something would fail on the board. papp_build.py runs it after every
build, papp_dev.py before every upload. Needs nothing but Python."""
import argparse
import struct
import sys

ARCH = {183: "arm64", 62: "x86_64", 40: "arm", 243: "riscv"}
RELATIVE = {183: 1027, 62: 8}                        # R_*_RELATIVE
ABS64 = {183: 257, 62: 1}
GLIBC_MAX = (2, 36)
LIBS = {"libc.so.6", "libm.so.6", "libpthread.so.0", "libdl.so.2", "librt.so.1", "ld-linux-aarch64.so.1", "ld-linux-x86-64.so.2"}
FROM_LAUNCHER = {"papp_host_bind", "papp_rt_thread_end"}
# interfaces of this launcher and their versions: what run/ offers
OFFERED = {"SYS": 5, "MEM": 4, "FS": 3, "THRD": 2, "DISP": 5, "AUDI": 1, "INPT": 6, "UI": 6, "GPU": 1}


class CheckError(Exception):
    pass


class Elf:
    """The parts of a 64-bit little-endian ELF file that matter here."""

    def __init__(self, data):
        self.d = data
        if data[:4] != b"\x7fELF":
            old = " (a P4 app: build it again for this launcher)" if data[:4] in (b"PAP2", b"PAPP") else ""
            raise CheckError("not a program file" + old)
        if len(data) < 64 or data[4] != 2 or data[5] != 1:
            raise CheckError("not a 64-bit program")
        (self.type, self.machine, _, self.entry, self.phoff, self.shoff, _, _, phsize, phnum, shsize, shnum, _) = \
            struct.unpack_from("<HHIQQQIHHHHHH", data, 16)
        self.ph = [struct.unpack_from("<IIQQQQQQ", data, self.phoff + i * phsize) for i in range(phnum)]
        self.dyn = {}
        self.needed = []
        for t, _, off, _, _, size, _, _ in self.ph:
            if t == 2:
                for o in range(off, off + size, 16):
                    tag, val = struct.unpack_from("<QQ", data, o)
                    if not tag:
                        break
                    if tag == 1:
                        self.needed.append(val)
                    self.dyn.setdefault(tag, val)
        self.needed = [self.str(v) for v in self.needed]
        self.rel = {}
        for tag, size in ((7, 8), (23, 2)):          # RELA, JMPREL
            for i in range(self.dyn.get(size, 0) // 24 if tag in self.dyn else 0):
                off, info, add = struct.unpack_from("<QQq", data, self.off(self.dyn[tag]) + i * 24)
                self.rel[off] = (info & 0xFFFFFFFF, info >> 32, add)
        self.relr()

    def relr(self):
        """RELR: relative relocations packed as bitmaps. The addend is in the file."""
        if 36 not in self.dyn:
            return
        where, base = self.off(self.dyn[36]), 0
        for i in range(self.dyn[35] // 8):
            e = struct.unpack_from("<Q", self.d, where + i * 8)[0]
            if e & 1:
                hits = [base + b * 8 for b in range(63) if e >> (b + 1) & 1]
                base += 63 * 8
            else:
                hits, base = [e], e + 8
            for h in hits:
                self.rel[h] = (RELATIVE.get(self.machine), 0, struct.unpack_from("<q", self.d, self.off(h))[0])

    def off(self, addr):
        for t, _, off, va, _, fsz, _, _ in self.ph:
            if t == 1 and va <= addr < va + fsz:
                return off + addr - va
        raise CheckError(f"broken file: nothing at address {addr:#x}")

    def cstr(self, o):
        return self.d[o:self.d.index(b"\0", o)].decode("utf-8", "replace")

    def str(self, i):
        return self.cstr(self.off(self.dyn[5]) + i)

    def symcount(self):
        if 4 in self.dyn:                            # HASH says it outright
            return struct.unpack_from("<I", self.d, self.off(self.dyn[4]) + 4)[0]
        o = self.off(self.dyn[0x6FFFFEF5])           # GNU_HASH: the end of the last chain
        nb, first, bloom, _ = struct.unpack_from("<IIII", self.d, o)
        buckets = o + 16 + bloom * 8
        last = max(struct.unpack_from(f"<{nb}I", self.d, buckets))
        if last < first:
            return first
        while not struct.unpack_from("<I", self.d, buckets + nb * 4 + (last - first) * 4)[0] & 1:
            last += 1
        return last + 1

    def symbols(self):
        """(name, defined, weak, address, version index)"""
        tab, ver = self.off(self.dyn[6]), self.dyn.get(0x6FFFFFF0)
        for i in range(1, self.symcount()):
            name, info, _, shndx, value, _ = struct.unpack_from("<IBBHQQ", self.d, tab + i * 24)
            v = struct.unpack_from("<H", self.d, self.off(ver) + i * 2)[0] & 0x7FFF if ver else 0
            yield self.str(name), bool(shndx), info >> 4 == 2, value, v

    def versions(self):
        """version index -> (library, "GLIBC_2.17")"""
        out, o = {}, self.dyn.get(0x6FFFFFFE)
        if not o:
            return out
        o = self.off(o)
        while True:
            _, cnt, file, aux, nxt = struct.unpack_from("<HHIII", self.d, o)
            a = o + aux
            for _ in range(cnt):
                _, _, other, name, anext = struct.unpack_from("<IHHII", self.d, a)
                out[other] = (self.str(file), self.str(name))
                a += anext
            if not nxt:
                return out
            o += nxt

    def ptr(self, addr):
        """The address a pointer in the file holds once loaded; None = it points to something outside."""
        r = self.rel.get(addr)
        if r is None:
            return struct.unpack_from("<Q", self.d, self.off(addr))[0]
        typ, sym, add = r
        if typ == RELATIVE.get(self.machine):
            return add
        if typ == ABS64.get(self.machine):
            _, _, _, shndx, value, _ = struct.unpack_from("<IBBHQQ", self.d, self.off(self.dyn[6]) + sym * 24)
            return value + add if shndx else None
        return None


def check(data, arch="arm64"):
    """-> (facts, errors, warnings). Raises CheckError if the file cannot be read at all."""
    e, err, warn = Elf(data), [], []
    facts = {"arch": ARCH.get(e.machine, f"machine {e.machine}")}
    if arch != "any" and facts["arch"] != arch:
        raise CheckError(f"built for {facts['arch']}, the board needs {arch}")
    if e.type != 3 or 6 not in e.dyn:
        raise CheckError("not a shared object: link it with papp_build.py")
    syms = list(e.symbols())
    mod = [s for s in syms if s[0] == "papp_module" and s[1]]
    if not mod:
        raise CheckError("no papp_module: not an app, or built without the SDK")

    o = mod[0][3]
    magic, fmt, count = struct.unpack_from("<IHH", data, e.off(o))
    if magic != 0x4D504150 or fmt != 1:
        raise CheckError(f"its module record is of another format (magic {magic:#x}, format {fmt})")
    imports, manifest, entry = e.ptr(o + 8), e.ptr(o + 16), e.ptr(o + 24)
    if not entry:
        err.append("it has no main()")
    m = data[e.off(manifest):][:92] if manifest else b""
    if len(m) < 92 or m[:4] != b"MANF":
        raise CheckError("no manifest: add PAPP_MANIFEST(...) to the app")
    text = lambda b: b.split(b"\0")[0].decode("utf-8", "replace")
    facts.update(id=text(m[8:40]), name=text(m[40:72]), version=text(m[72:88]), hidden=False)
    facts["hidden"] = bool(struct.unpack_from("<I", data, e.off(manifest) + 92)[0] & 2)
    if not facts["id"] or not facts["name"]:
        err.append("the manifest needs an id and a name")
    if not facts["version"]:
        warn.append("no version: put a version.txt (1.0.0) beside the source")

    facts["imports"] = []
    for i in range(count):
        p = e.off(imports + i * 16)
        name = data[p:p + 4].decode("latin-1").strip()
        ver, flags = struct.unpack_from("<HH", data, p + 4)
        facts["imports"].append((name, ver, flags))
        if not flags & 1 and OFFERED.get(name, 0) < ver:
            err.append(f"it requires the interface {name} v{ver}; this launcher has " + (f"v{OFFERED[name]}" if name in OFFERED else "none"))

    for lib in e.needed:
        if lib not in LIBS:
            err.append(f"it needs the library {lib}: only the C library is there. Link it into the app")
    vers = e.versions()
    for name, defined, weak, _, v in syms:
        if defined or not name:
            continue
        lib, ver = vers.get(v, ("", ""))
        if ver.startswith("GLIBC_"):
            nums = tuple(int(x) for x in ver[6:].split(".") if x.isdigit())
            if nums[:2] > GLIBC_MAX:
                err.append(f"{name} is of {ver}; the board has 2.{GLIBC_MAX[1]}")
        elif not weak and name not in FROM_LAUNCHER:
            err.append(f"nobody provides {name}()")
    for t, flags, _, _, _, _, _, align in e.ph:
        if t == 0x6474E551 and flags & 1:
            err.append("it wants an executable stack")
        if t == 1 and flags & 3 == 3:
            err.append("a part of it is writable and executable at once")
        if t == 1 and align < 4096:
            err.append(f"its parts are aligned to {align} bytes, less than a page")
    if 22 in e.dyn:
        err.append("its code is not position independent: compile with -fPIC")
    return facts, err, warn


def report(path, arch="arm64", quiet=False, out=sys.stdout):
    """-> True if the app can go to a board"""
    try:
        with open(path, "rb") as f:
            data = f.read()
        facts, err, warn = check(data, arch)
    except (CheckError, OSError) as e:
        facts, err, warn = None, [str(e)], []
    except (struct.error, ValueError, IndexError, KeyError):
        facts, err, warn = None, ["broken file"], []
    for x in warn:
        print(f"{path}: warning: {x}", file=out)
    for x in err[:20]:
        print(f"{path}: error: {x}", file=out)
    if len(err) > 20:
        print(f"{path}: ... and {len(err) - 20} more", file=out)
    if not err and not quiet:
        need = [f"{n} v{v}" for n, v, f in facts["imports"] if not f & 1]
        print(f"{path}: ok: {facts['name']} ({facts['id']}) {facts['version'] or '-'}, {facts['arch']}, "
              f"{len(data):,} bytes, requires {', '.join(need) or 'nothing'}", file=out)
    return not err


def main():
    ap = argparse.ArgumentParser(description="Check .papp files for the SBC Launcher")
    ap.add_argument("files", nargs="+")
    ap.add_argument("--arch", default="arm64", choices=["arm64", "x86_64", "any"])
    ap.add_argument("--quiet", action="store_true", help="print only problems")
    a = ap.parse_args()
    return 0 if all([report(f, a.arch, a.quiet) for f in a.files]) else 1


if __name__ == "__main__":
    sys.exit(main())
