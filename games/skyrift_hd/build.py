#!/usr/bin/env python3
"""python games/skyrift_hd/build.py -> build/apps/skyrift_hd/skyrift_hd.papp"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "sdk", "tools"))
import papp_build  # noqa: E402

SOURCES = [s + ".c" for s in "main sim gl geo tex ship world fx render ui audio".split()]

# the letters are Montserrat: its licence must go along with the program
LEGAL = os.path.join(papp_build.SDK, "v1compat", "legal.c")
FONTS = os.path.join(papp_build.SDK, "include", "papp", "fonts", "NOTICE-montserrat.txt")

if __name__ == "__main__":
    print(papp_build.build("skyrift_hd", [os.path.join(HERE, s) for s in SOURCES] + [LEGAL],
                           per_file_cflags={LEGAL: ['-DNOTICE="Skyrift HD: MIT, Copyright (c) 2026 Gil Tal. Its letters:"', f'-DLEGAL="{FONTS}"']}, icon_dir=HERE, app_cflags=["-Wno-misleading-indentation"], version_dir=HERE, clock="steady", menu=papp_build.START))
