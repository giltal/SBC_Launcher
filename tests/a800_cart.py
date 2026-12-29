#!/usr/bin/env python3
"""Atari 5200 cartridges: the type the emulator is told, by size and start address (sdk/v1compat/v1_a800.h). Needs a C compiler: a800_cart.py [cc]"""
import os, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__)); bad = 0
with tempfile.TemporaryDirectory() as d:
    c, exe = os.path.join(d, "t.c"), os.path.join(d, "t")
    with open(c, "w") as f:
        f.write('#define V1_A800_TEST\n#include "v1_a800.h"\nint main(int n, char **a) { (void)n; puts(v1_a800_cart_type(a[1])); return 0; }\n')
    subprocess.run([sys.argv[1] if sys.argv[1:] else "cc", "-Wall", "-Werror", "-I" + os.path.join(HERE, "..", "sdk", "v1compat"), c, "-o", exe], check=True)
    for what, size, start, want in (("4 KB", 4096, 0xb000, "20"), ("8 KB", 8192, 0xa000, "19"), ("16 KB, starts in the first chip", 16384, 0x6000, "6"), ("16 KB, starts high", 16384, 0xa1d7, "16"),
                                    ("16 KB, no code at the start", 16384, 0x86b6, "6"), ("16 KB, code at the start", 16384, -0x86b6, "16"),
                                    ("32 KB", 32768, 0x4000, "4"), ("40 KB", 40960, 0xa000, "7"), ("an odd size", 5000, 0, "4"), ("an empty file", 0, 0, "4")):
        p = os.path.join(d, "x.a52")
        with open(p, "wb") as f:
            b = bytearray(size)
            if start:
                b[-2:] = abs(start).to_bytes(2, "little")
                if start < 0: b[-start - 0x8000] = 0xa2                       # LDX: a program begins here
            f.write(b)
        got = subprocess.run([exe, p], capture_output=True, text=True).stdout.strip()
        ok = got == want; bad |= not ok
        print(("PASS" if ok else "FAIL"), f"Atari 5200, {what}: type {got}")
sys.exit(bad)
