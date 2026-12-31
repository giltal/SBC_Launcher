#!/usr/bin/env python3
"""python apps/boardbench/build.py -> build/apps/boardbench/boardbench.papp"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "sdk", "tools"))
import papp_build  # noqa: E402

CM = [os.path.join(HERE, "coremark", s + ".c") for s in "core_main core_list_join core_matrix core_state core_util core_portme".split()]
FLAGS = "-O3"       # one set of flags for every board: the same program is measured everywhere. CoreMark wants them in its report
CPU = "-O3 -mcpu=cortex_a53"

# the letters are Montserrat: its licence must go along with the program
LEGAL = os.path.join(papp_build.SDK, "v1compat", "legal.c")
FONTS = os.path.join(papp_build.SDK, "include", "papp", "fonts", "NOTICE-montserrat.txt")

if __name__ == "__main__":
    per = {s: [FLAGS, "-Dmain=coremark_main", f'-DBENCH_FLAGS="{CPU}"', "-DPERFORMANCE_RUN=1", "-w"] for s in CM}
    per |= {os.path.join(HERE, s): [FLAGS] for s in ("cpu.c", "mem.c")}
    per[LEGAL] = ['-DNOTICE="Board Benchmark: MIT, Copyright (c) 2026 Gil Tal. CoreMark is a trademark of EEMBC; its program is under the Apache License 2.0. The letters:"', f'-DLEGAL="{FONTS}"']
    print(papp_build.build("boardbench", [os.path.join(HERE, s + ".c") for s in "main cpu mem gpu card".split()] + CM + [os.path.join(papp_build.SDK, "src", "ui", "ui.c"), LEGAL],
                           includes=[HERE, os.path.join(HERE, "coremark")], per_file_cflags=per, icon_dir=HERE, version_dir=HERE, clock="full",
                           app_cflags=["-DUI_W=1280", "-DUI_H=720", "-Wno-misleading-indentation"]))
