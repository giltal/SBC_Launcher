#!/usr/bin/env python3
"""python games/gorgewing_hd/build.py -> build/apps/gorgewing_hd/gorgewing_hd.papp"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "sdk", "tools"))
import papp_build  # noqa: E402

SOURCES = ["main.c", "sim.c", "canyon.c", "gl.c", "geo.c", "tex.c", "models.c", "world.c", "fx.c", "render.c", "ui.c", "audio.c"]

# the letters are Montserrat: its licence must go along with the program
LEGAL = os.path.join(papp_build.SDK, "v1compat", "legal.c")
FONTS = os.path.join(papp_build.SDK, "include", "papp", "fonts", "NOTICE-montserrat.txt")

if __name__ == "__main__":
    print(papp_build.build("gorgewing_hd", [os.path.join(HERE, s) for s in SOURCES] + [LEGAL],
                           per_file_cflags={LEGAL: ['-DNOTICE="Gorgewing HD: MIT, Copyright (c) 2026 Gil Tal. Its letters:"', f'-DLEGAL="{FONTS}"']}, icon_dir=HERE, app_cflags=["-Wno-misleading-indentation"], version_dir=HERE, menu=papp_build.START))
