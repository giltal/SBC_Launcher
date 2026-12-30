"""What papp_build.py changes for a v1 game of the P4, besides its papp_syscalls.c (see v1_linux.c).
name: dict(add=[extra sources here], flags={source file: extra compiler flags}, include=header for every source but those in skip,
low=True: the game keeps addresses in 32 bits; it and its memory go below 2 GB, see low.ld and v1_low.c)"""
import os
HERE = os.path.dirname(os.path.abspath(__file__))
PILOT = ["-include", os.path.join(HERE, "pilot.h")]
def quit_(flag): return ["-include", os.path.join(HERE, "v1_quit.h"), "-DV1_QUIT=" + flag]
GAMES = {
    "doom": dict(add=["v1_doom.c"], flags={"papp_i_sound.c": ["-Dopl_synth_player=v1_doom_player"], "d_client.c": ["-DI_GetTime=v1_doom_time"]}),
    "quake": dict(add=["v1_quake.c"], low=True, include="v1_low.h", flags={"papp_sys.c": ["-D__wrap_malloc=v1_low_malloc", "-D__wrap_free=v1_low_free"]}),
    "opentyrian": dict(include="v1_tyrian.h", skip=["v1_host.c", "v1_linux.c", "v1_pipe.c"]),
    "duke3d": dict(add=["v1_duke3d.c", "v1_duke3d_pad.c"], low=True, include="v1_duke3d.h",
                   flags={"papp_sdl_event.c": ["-Dinput_gamepad_read(s)=input_gamepad_read(s), v1_duke3d_pad(s)"]}),
}
# other apps: {name: {source file: extra compiler flags}}
APPS = {
    "whackamole": {"main.c": ["-include", os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "e3d", "pad_touch.h"), "-DPAD_TOUCH_ON=pause_btn"]},   # touch only
    "descent": {"gameseq.cpp": PILOT},
    "a800": {"atari800_run.cpp": ["-include", os.path.join(HERE, "v1_a800.h")] + quit_("a800_quit_flag")},
    "lynx": {"handy_run.cpp": quit_("hn_exitRequested")},
    "spectrum": {"spectrum_run.c": quit_("zx_quit_flag")},
    "descent2": {"gameseq.cpp": PILOT, "netmisc.cpp": ["-UP4_DESCENT"]},          # "fix is a long", which on arm64 it is not
}
# ours differ from the P4's of the same number: they end when asked (v1_quit.h); 5200 cartridges of every size
VERSIONS = {"a800": "0.2.2", "lynx": "0.2.1", "spectrum": "0.2.1"}
# licences that ask for their text to go along with the program: (a line before it, the file: beside one of the app's sources, or here)
BUILD = "'Build Engine & Tools' Copyright (c) 1993-1997 Ken Silverman. Ken Silverman's official web site: http://www.advsys.net/ken " \
        "See the included license file BUILDLIC.TXT for license info: it follows. This program has been modified from Ken Silverman's original release."
LEGAL = {
    "duke3d": (BUILD, os.path.join("duke3d", "Engine", "LICENSE")),
    "descent": ("Descent: licences", os.path.join("chocolate", "copying.txt")),
    "descent2": ("Descent II: licences", os.path.join("chocolate", "copying.txt")),
    "spectrum": ("ZX Spectrum: spectemu, GPL-2.0-or-later, with the ROM of the ZX Spectrum", os.path.join(HERE, "spectrum_rom.txt")),
    "a800": ("Atari 800: atari800, GPL-2.0-or-later, with the ROMs of Altirra", os.path.join(HERE, "a800_rom.txt")),
}
