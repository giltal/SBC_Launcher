#!/usr/bin/env python3
"""Builds an app for the SBC Launcher. Same command line and build() as the P4's papp_build.py.

  python sdk/tools/papp_build.py --name hello --src apps/hello/main.c
  python sdk/tools/papp_build.py ../ESP32_P4_Launcher/apps/clock/build.py      an app's own build script, unchanged

Output: build/apps/<name>/<name>.papp, the same with debug information as <name>.elf (for papp_dev.py crash --elf),
and the icon.png beside the first source. The version comes from a version.txt ("1.2.0") beside the first source or
the build script.

The compiler is zig (python -m pip install ziglang): one download, also on Windows, no WSL. It is pinned to glibc 2.36.
PAPP_CC=gcc builds for this computer instead, for tests; PAPP_OUT=<folder> puts everything there instead of build/apps.
"""
import argparse
import importlib.util
import os
import re
import runpy
import shlex
import shutil
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
SDK = os.path.dirname(HERE)
ROOT = os.path.dirname(SDK)
sys.path.insert(0, HERE)
import papp_check  # noqa: E402

TARGET = ["-target", "aarch64-linux-gnu.2.36", "-mcpu=cortex_a53"]
CFLAGS = ["-O2", "-g", "-fPIC", "-fvisibility=hidden", "-ffunction-sections", "-fdata-sections", "-fno-common",
          "-fno-strict-aliasing", "-Wall", "-Wno-date-time", "-Dmain=papp_main", "-include", os.path.join(SDK, "include", "libc", "main.h"),
          "-I" + os.path.join(ROOT, "abi"), "-I" + os.path.join(SDK, "include"), "-I" + os.path.join(SDK, "include", "libc")]
# flags in P4 build scripts that mean nothing here
DROP = re.compile(r"-march=.*|-mabi=.*|-mcmodel=.*|-mtune=.*|-msave-restore|-lstdc\+\+|-lsupc\+\+|-lgcc|-fno-tree-.*|-g0|-Wl,--allow-multiple-definition|-lGL|-lGLESv2|-lEGL")
CXX = (".cpp", ".cc", ".cxx", ".C")
SCRIPTED = False     # running an app's own build.py
MENU, X, START = 1 << 31, 1 << 2, 1 << 9     # PAPP_BTN_MENU, PAPP_BTN_X, PAPP_BTN_START
# P4 apps with a menu of their own and what opens it. MENU also is a touch at the left edge, which the P4's odroid layer knows
MENUS = {"nes": MENU, "gw": X, "ngp": X, "ws": X, "doom": X, "opentyrian": X, "quake": MENU, "duke3d": MENU, "descent2": START}
CLOCKS = ("auto", "steady", "full")      # PAPP_CLOCK_*
ICON_SIZE = 88       # what the home screen shows; other sizes are scaled to it


def compiler(cxx=False):
    own = shlex.split(os.environ.get("PAPP_CC", ""))
    if own:
        return [own[0].replace("gcc", "g++").replace("clang", "clang++") if cxx else own[0]] + own[1:]
    if importlib.util.find_spec("ziglang") is None:
        sys.exit("papp_build: the compiler is missing. Install it with:  python -m pip install ziglang")
    return [sys.executable, "-m", "ziglang", "c++" if cxx else "cc"] + TARGET


def copy_icon(src_dir, out_dir):
    icon = os.path.join(src_dir, "icon.png")
    if not os.path.isfile(icon):
        return
    with open(icon, "rb") as f:
        head = f.read(24)
    if head[:8] != b"\x89PNG\r\n\x1a\n":
        print(f"papp_build: warning: {icon} is not a PNG, skipped", file=sys.stderr)
        return
    w, h = struct.unpack(">II", head[16:24])
    if w != h or max(w, h) > 4 * ICON_SIZE:
        print(f"papp_build: warning: {icon} is {w}x{h}; {ICON_SIZE}x{ICON_SIZE} is best", file=sys.stderr)
    shutil.copyfile(icon, os.path.join(out_dir, "icon.png"))


def app_version(sources, version_dir=None):
    dirs = [version_dir] if version_dir else [os.path.dirname(os.path.abspath(sources[0])),
                                              os.path.dirname(os.path.abspath(sys.argv[0]))]
    for d in dirs:
        path = os.path.join(d, "version.txt")
        if os.path.isfile(path):
            with open(path, encoding="utf-8") as f:
                v = f.read().strip()
            if not re.fullmatch(r"[0-9]+[.][0-9]+[.][0-9]+", v):
                sys.exit(f"papp_build: {path}: expected a version like 1.2.0, got {v!r}")
            return v
    return None


def v1_game(name, sources):
    """A P4 game brings its own C library glue: ours takes its place. -> sources, {file name: flags}, linker flags"""
    sources = [s for s in sources if os.path.basename(s) != "cxx_papp.c"]      # pthreads for C++: glibc has them
    v1 = os.path.join(SDK, "v1compat")
    table = runpy.run_path(os.path.join(v1, "games.py"))
    legal, legal_flags = [], {}
    if name in table["LEGAL"]:
        notice, text = table["LEGAL"][name]
        at = next(d for d in (os.path.dirname(os.path.abspath(s)) for s in sources) if os.path.exists(os.path.join(d, text)))
        legal, legal_flags = [os.path.join(v1, "legal.c")], {"legal.c": [f'-DNOTICE="{notice}"', f'-DLEGAL="{os.path.join(at, text)}"']}
    if not any(os.path.basename(s) == "papp_syscalls.c" for s in sources):
        return list(sources) + legal, dict(table["APPS"].get(name, {}), **legal_flags), []
    game = table["GAMES"].get(name, {})
    low = game.get("low")
    sources = [s for s in sources if os.path.basename(s) != "papp_syscalls.c"] + \
        [os.path.join(v1, f) for f in ["v1_linux.c"] + game.get("add", [])]
    flags = {os.path.basename(s): game.get("flags", {}).get(os.path.basename(s), []) +
             (["-include", os.path.join(v1, game["include"])] if "include" in game and os.path.basename(s) not in game.get("skip", ()) else []) for s in sources}
    flags.update(legal_flags)
    return sources + legal + ([os.path.join(v1, "v1_low.c")] if low else []), flags, ["-Wl,-T," + os.path.join(v1, "low.ld")] if low else []


def e3d_game(sources):
    """An app built with the e3d engine draws with the GPU: sdk/e3d/e3d_gl.c takes the place of the engine's own drawing
    (docs/E3D.md). PAPP_E3D=cpu leaves the engine as it is. -> sources, {source: flags}"""
    if os.environ.get("PAPP_E3D") == "cpu" or not any(os.path.basename(s) == "e3d_render.c" for s in sources):
        return sources, {}
    e3d = os.path.join(SDK, "e3d")
    engine = ("e3d.c", "e3d_render.c")
    flags = {s: ["-include", os.path.join(e3d, "soft_names.h" if os.path.basename(s) in engine else "game.h")] for s in sources}
    return list(sources) + [os.path.join(e3d, "e3d_gl.c")], flags


def calls_gl(obj):
    """Does it name a function like glClear? One too many does no harm: the linker drops what is not called."""
    with open(obj, "rb") as f:
        return re.search(rb"\0gl[A-Z]\w+\0", f.read()) is not None


def build(name, sources, includes=(), libc=False, out_dir=None, link_base=0, extra_cflags=(), fast_link_base=0, libc_glue=True,
          app_cflags=(), per_file_cflags=None, extra_ldflags=(), icon_dir=None, jobs=None, extra_libs=(), version_dir=None, module=False, clock="auto", menu=None):
    """The P4's build(). libc, libc_glue and the link bases have no meaning here: every app has the whole C library.
    extra_cflags: every file; app_cflags: the app's sources only; per_file_cflags: {source: [flags]}, last.
    clock: how fast the processor is at least while the app runs, one of CLOCKS (docs/APPS.md); not on the P4.
    menu: the button that opens the app's own menu, PAPP_BTN_*, for "Game menu" in the HOME menu; None: as MENUS says."""
    if module:
        sys.exit(f"papp_build: {name}: codec modules do not exist on this launcher")
    theirs = out_dir if SCRIPTED else None
    if SCRIPTED or not out_dir:
        out_dir = os.path.join(os.environ.get("PAPP_OUT") or os.path.join(ROOT, "build", "apps"), name)
    obj_dir = os.path.join(out_dir, "obj")
    os.makedirs(obj_dir, exist_ok=True)
    if theirs and os.path.abspath(theirs) != os.path.abspath(out_dir):
        borrow(theirs, out_dir)
    runtime = [os.path.join(SDK, "runtime", f) for f in ("sdk_module.c", "libc_extra.c")]
    if menu is None:
        menu = MENU if any(os.path.basename(s) == "odroid_papp.c" for s in sources) else MENUS.get(name, 0)
    sources, quirks, v1_link = v1_game(name, sources)
    version = runpy.run_path(os.path.join(SDK, "v1compat", "games.py"))["VERSIONS"].get(name) or app_version(sources, version_dir)
    sources, e3d_flags = e3d_game(sources)
    own = [f'-DPAPP_APP_VERSION="{version}"'] if version else []
    per_file_cflags = per_file_cflags or {}

    def clean(flags):
        return ["-Dmain=papp_main" if f == "-Umain" else f for f in flags if not DROP.fullmatch(f)]

    # __FILE__ must not carry the builder's folders and user name into an app; the last that fits wins
    maps = [f"-ffile-prefix-map={d.rstrip(chr(47) + chr(92))}{sep}=" for d in (os.path.expanduser("~"), ROOT) for sep in {"/", os.sep}]
    maps += [f"-ffile-prefix-map={os.path.dirname(os.path.abspath(s))}{os.sep}=" for s in sources[:1]]

    def job(i, src):
        obj = os.path.join(obj_dir, f"{i:04d}_" + os.path.splitext(os.path.basename(src))[0] + ".o")
        flags = CFLAGS + maps + ["-I" + d for d in includes] + clean(extra_cflags)
        flags += [f"-DPAPP_CLOCK={CLOCKS.index(clock)}", f"-DPAPP_MENU={menu}u"]
        if src not in runtime:
            flags += clean(app_cflags) + own + quirks.get(os.path.basename(src), []) + e3d_flags.get(src, []) + clean(per_file_cflags.get(src, []))
        # the last -Dmain wins, without a warning about the others
        last = max(k for k, f in enumerate(flags) if f.startswith("-Dmain="))
        flags = [f for k, f in enumerate(flags) if not f.startswith("-Dmain=") or k == last]
        return compiler(src.endswith(CXX)) + flags + ["-c", src, "-o", obj], src, obj

    todo = [job(i, src) for i, src in enumerate(runtime + sources)]      # numbered: engines reuse file names in different folders
    with ThreadPoolExecutor(max_workers=jobs or os.cpu_count() or 4) as pool:
        codes = list(pool.map(lambda t: subprocess.run(t[0]).returncode, todo))
    failed = [t[1] for t, c in zip(todo, codes) if c]
    if failed:
        sys.exit(f"papp_build: {name}: {len(failed)} file(s) failed to compile, e.g. {failed[0]}")

    if any(calls_gl(t[2]) for t in todo):
        gl = os.path.join(SDK, "runtime", "gl_calls.c")
        runtime.append(gl)
        todo.append(job(len(todo), gl))
        if subprocess.run(todo[-1][0]).returncode:
            sys.exit(f"papp_build: {name}: {gl} failed to compile")

    rsp = os.path.join(out_dir, "objs.rsp")          # hundreds of objects pass Windows' command line limit
    with open(rsp, "w", encoding="utf-8") as f:
        f.write("\n".join('"' + t[2].replace("\\", "/") + '"' for t in todo) + "\n")
    papp, elf = (os.path.join(out_dir, name + x) for x in (".papp", ".elf"))
    link = compiler(any(s.endswith(CXX) for s in sources)) + ["-shared", "-fPIC", "-Wl,--gc-sections", "-Wl,-soname," + name + ".papp",
                                                             "@" + rsp] + clean(extra_ldflags) + v1_link + clean(extra_libs) + ["-lm"]
    for out, strip in ((elf, []), (papp, ["-s"])):
        if subprocess.run(link + strip + ["-o", out]).returncode:
            sys.exit(f"papp_build: {name}: the link failed")
    copy_icon(icon_dir or os.path.dirname(os.path.abspath(sources[0])), out_dir)
    if not papp_check.report(papp, "any" if os.environ.get("PAPP_CC") else "arm64"):
        os.remove(papp)
        sys.exit(1)
    # the P4's build_all.py looks for this line
    print(f"{name}: {papp} (v{version or ' none: no version.txt'}, {os.path.getsize(papp):,} B)")
    return elf, papp


borrowed = []        # (a folder made for a script, where its content goes, the first parent that was not there before)


def borrow(theirs, ours):
    """Some P4 scripts name a folder in the P4 repository and copy an icon there after the build. Our output does not
    go there; the folder exists only while the script runs."""
    theirs = top = os.path.abspath(theirs)
    if os.path.exists(theirs):
        return
    while not os.path.exists(os.path.dirname(top)):
        top = os.path.dirname(top)
    os.makedirs(theirs)
    borrowed.append((theirs, ours, top))


def give_back():
    for theirs, ours, top in reversed(borrowed):
        for f in os.listdir(theirs):
            if os.path.isfile(os.path.join(theirs, f)):
                shutil.move(os.path.join(theirs, f), os.path.join(ours, f))
        d = theirs
        while len(d) >= len(top):
            try:
                os.rmdir(d)                          # only if it is empty
            except OSError:
                break
            d = os.path.dirname(d)


def run_script(path, args):
    """An app's own build.py: its "import papp_build" gets this file, whatever its sys.path says."""
    global SCRIPTED
    SCRIPTED = True
    sys.dont_write_bytecode = True
    me = sys.modules[__name__]
    sys.modules["papp_build"] = me
    path = os.path.abspath(path)
    sys.argv = [path] + args
    sys.path.insert(0, os.path.dirname(path))
    try:
        runpy.run_path(path, run_name="__main__")
    finally:
        give_back()


def main():
    if len(sys.argv) > 1 and sys.argv[1].endswith(".py"):
        return run_script(sys.argv[1], sys.argv[2:])
    ap = argparse.ArgumentParser(description="Build an app for the SBC Launcher, or run an app's own build.py")
    ap.add_argument("--name", required=True)
    ap.add_argument("--src", nargs="+", required=True)
    ap.add_argument("--inc", nargs="*", default=[])
    ap.add_argument("--libc", action="store_true", help="for the P4's sake: the C library is always there")
    ap.add_argument("--out")
    ap.add_argument("--target", default="sbc", choices=["sbc"])
    ap.add_argument("--clock", default="auto", choices=CLOCKS, help="the processor while the app runs; see docs/APPS.md")
    ap.add_argument("--menu", type=lambda t: int(t, 0), help="the button that opens the app's own menu, PAPP_BTN_*; see docs/APPS.md")
    a = ap.parse_args()
    build(a.name, a.src, a.inc, a.libc, a.out, clock=a.clock, menu=a.menu)


if __name__ == "__main__":
    main()
