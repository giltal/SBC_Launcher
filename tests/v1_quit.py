#!/usr/bin/env python3
"""The P4's Atari 800, Lynx and ZX Spectrum end when the launcher asks (sdk/v1compat/v1_quit.h): reading the pad sets the program's own flag. Needs a C compiler: v1_quit.py [cc]"""
import os, subprocess, sys, tempfile
S = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "sdk", "v1compat")
with tempfile.TemporaryDirectory() as d:
    os.mkdir(os.path.join(d, "papp"))
    open(os.path.join(d, "papp", "papp.h"), "w").write("#include <stdbool.h>\nbool papp_exit_requested(void);\n")
    open(os.path.join(d, "odroid_input.h"), "w").write("void odroid_input_gamepad_read(int *s);\n")
    open(os.path.join(d, "t.c"), "w").write("""static volatile bool quit; static int reads, asked;
void (odroid_input_gamepad_read)(int *s) { reads++; *s = reads; } bool papp_exit_requested(void) { return asked; }
int main(void) { int s = 0, n = 0; while (!quit && n < 100) { odroid_input_gamepad_read(&s); if (++n == 10) asked = 1; } return n == 11 && reads == 11 && s == 11 ? 0 : 1; }\n""")
    for cc in ([], ["-xc++"]):
        t = os.path.join(d, "t")
        subprocess.run([sys.argv[1] if len(sys.argv) > 1 else "cc", *cc, "-Wall", "-Werror", "-I" + d, "-include", os.path.join(S, "v1_quit.h"), "-DV1_QUIT=quit", os.path.join(d, "t.c"), "-o", t], check=True)
        if subprocess.run([t]).returncode: sys.exit("FAIL an old emulator does not end when asked")
sys.path.insert(0, S); import games
for n in ("a800", "lynx", "spectrum"):
    if not any("v1_quit.h" in x for f in games.APPS[n].values() for x in f): sys.exit("FAIL %s does not end when asked" % n)
print("PASS the P4's emulators with their own loop end when the launcher asks")
