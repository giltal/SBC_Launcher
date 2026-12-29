#!/usr/bin/env python3
"""Builds the emulators that are libretro cores, each as one app: python3 sdk/libretro/build.py [a26 gba psx ...]     (Linux or WSL)
Output: build/apps/<name>/<name>.papp (PAPP_OUT as with papp_build.py). See docs/EMULATORS.md.

The cores' sources are not in this repository: they are fetched, at the version in emus.py, into LIBRETRO_SRC (default ~/lr).
Patches: LIBRETRO_PATCHES = the folder package/retroarch of giltal/RetroArch-PI (default ~/RetroArch-PI/buildroot-external/package/retroarch),
and sdk/libretro/patches/<name of the emulator or of its source>/. EMU_DEBUG=1: with symbols and a profiler; sdk/libretro/profile.py reads what it writes. The core's own makefile runs with our compiler; where it would link its library,
the host is linked in and the result is an app."""
import json
import os
import re
import shlex
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SDK = os.path.dirname(HERE)
ROOT = os.path.dirname(SDK)
sys.path[:0] = [HERE, os.path.join(SDK, "tools")]
import papp_build  # noqa: E402
import papp_check  # noqa: E402
from emus import EMUS  # noqa: E402
import names  # noqa: E402

SRC = os.path.abspath(os.path.expanduser(os.environ.get("LIBRETRO_SRC", "~/lr")))
PATCHES = os.path.abspath(os.path.expanduser(os.environ.get("LIBRETRO_PATCHES", "~/RetroArch-PI/buildroot-external/package/retroarch")))
DROP = re.compile(r"-march=.*|-mcpu=.*|-mtune=.*|-mfpu=.*|-mfloat-abi=.*|-static-libgcc|-static-libstdc\+\+|-lstdc\+\+|-lgcc.*|-lGLESv2|-lEGL|-lGL|-s|-Wl,-?-version-script.*|-Wl,-soname.*|-Wl,-h,.*|-Wl,-O1|-fuse-ld=.*|-flto.*|-fno-fat-lto-objects|-fipa-.*|-frename-registers|-fuse-linker-plugin|-Wl,--?no-undefined.*|-Wl,-z,defs|-rdynamic")
MAP = "{ global: papp_module; local: *; };\n"


def run(cmd, **k):
    if subprocess.run(cmd, **k).returncode:
        sys.exit("build.py: failed: " + " ".join(map(str, cmd))[:300])


def fetch(e):
    d = os.path.join(SRC, e["src"])
    if not os.path.isdir(os.path.join(d, ".git")):
        os.makedirs(d, exist_ok=True)
        run(["git", "init", "-q"], cwd=d)
        run(["git", "remote", "add", "origin", e["git"][0]], cwd=d)
        run(["git", "fetch", "-q", "--depth", "1", "origin", e["git"][1]], cwd=d)
        run(["git", "checkout", "-q", "FETCH_HEAD"], cwd=d)
        run(["git", "submodule", "update", "-q", "--init", "--recursive", "--depth", "1"], cwd=d)
    return d


def patch(name, e, d):
    """Once each: .papp-patches says which are in."""
    mark = os.path.join(d, ".papp-patches")
    done = open(mark).read().split("\n") if os.path.exists(mark) else []
    for folder in ([os.path.join(PATCHES, e["patches"])] if "patches" in e else []) + [os.path.join(HERE, "patches", n) for n in dict.fromkeys((name, e["src"]))]:
        for f in sorted(os.listdir(folder)) if os.path.isdir(folder) else []:
            if f.endswith(".patch") and f not in done:
                run(["patch", "-p1", "-s", "-N", "-i", os.path.join(folder, f)], cwd=d)
                with open(mark, "a") as m:
                    m.write(f + "\n")


def config(name, e, known={}):
    q = lambda s: json.dumps(s, ensure_ascii=False)
    d = {"ID": q("emu." + name), "NAME": q(e["name"]), "DIR": q(name), "EXT": q(e["ext"]), "HELP": q(e.get("help", "")), "STATE_EXT": q(e.get("state_ext", ".sav")), "EXCLUDE": q(e.get("exclude", "neogeo.zip")),
         "SQUARE": e.get("square", 0), "XY_MENU": e.get("xy_menu", 0), "BY_LABEL": e.get("by_label", 0), "STICK_IS_PAD": e.get("stick", 0), "STATES": e.get("states", 1), "STATE_AFTER": e.get("state_after", 2),
         "LATENCY": e.get("latency", 100), "GL": e.get("gl", 0), "KEEP": e.get("keep", 0) if os.environ.get("EMU_KEEP") != "0" else 0, "GL_RESIZE": e.get("gl_resize", 1), "UNLOAD": e.get("unload", 1), "OWN_PACE": e.get("own_pace", 0), "DEVICE": e.get("device", "RETRO_DEVICE_JOYPAD")}
    t = "#pragma once\n" + "".join(f"#define EMU_{k} {v}\n" for k, v in d.items())
    t += "static const char *const emu_roots[] = { " + ", ".join(q("/sd/roms/" + r) for r in e["roots"]) + ", 0 };\n"
    return t + "static const char *const emu_opts[][2] = { " + "".join("{ %s, %s }, " % (q(k), q(v)) for k, v in e.get("opts", {}).items()) + "{ 0, 0 } };\n" + ("#define EMU_NAMES 1\nstatic const char emu_names[] =\n" + "".join(q(f"{k}={v}\n") + "\n" for k, v in sorted(known.items())) + ";\n" if known else "")


def host(name, e, work):
    """The launcher's side, compiled as papp_build.py does it. -> objects"""
    with open(os.path.join(work, "emu_cfg.h"), "w", encoding="utf-8") as f:
        f.write(config(name, e, names.table(e["names"], os.path.join(SRC, e["src"])) if "names" in e else {}))
    ver = os.path.join(HERE, "version.txt")
    with open(os.path.join(SDK, "runtime", "gl_calls.c"), encoding="utf-8") as f, open(os.path.join(work, "gl_weak.h"), "w") as g:
        g.write("".join(f"#pragma weak {n}\n" for n in sorted(set(re.findall(r"\bgl[A-Z]\w*", f.read())))))      # a core's own come first
    out = []
    for s in [os.path.join(SDK, "runtime", f) for f in ("sdk_module.c", "libc_extra.c")] + ([os.path.join(SDK, "runtime", "gl_calls.c")] if e.get("gl") else []) + [os.path.join(HERE, "host.c")]:
        o = os.path.join(work, os.path.basename(s)[:-2] + ".o")
        run(papp_build.compiler() + papp_build.CFLAGS + ["-I" + work, f"-ffile-prefix-map={ROOT}/=", *(["-DEMU_PROFILE"] if os.environ.get("EMU_DEBUG") else []), f'-DPAPP_APP_VERSION="{open(ver).read().strip()}"', f"-DPAPP_CLOCK={papp_build.CLOCKS.index(e.get('clock', 'auto'))}", f"-DPAPP_MENU={papp_build.MENU}u", "-Wno-misleading-indentation", "-Wno-deprecated-non-prototype"] + (["-include", os.path.join(work, "gl_weak.h")] if s.endswith("gl_calls.c") else []) + ["-c", s, "-o", o])
        out.append(o)
    if "legal" in e:                                     # the licence, in the program
        o = os.path.join(work, "legal.o")
        run(papp_build.compiler() + papp_build.CFLAGS + [f'-DNOTICE="{e["name"]}: {e["src"]}, {e["git"][0]} at {e["git"][1]}, built by github.com/giltal/SBC_Launcher (sdk/libretro)"', f'-DLEGAL="{os.path.join(SRC, e["src"], e["legal"])}"',
            "-c", os.path.join(SDK, "v1compat", "legal.c"), "-o", o])
        out.append(o)
    return out


def tools(work, objs, debug, first=None):
    """lrcc and lrc++: our compiler, but what the core's makefile would link into a library becomes an app."""
    zig = papp_build.compiler()                          # python -m ziglang cc -target ...
    import ziglang
    exe = os.path.join(os.path.dirname(ziglang.__file__), "zig")
    with open(os.path.join(work, "papp.map"), "w") as f:
        f.write(MAP)
    for n, cxx in (("lrcc", False), ("lrc++", True)):
        t = f"""#!/usr/bin/env python3 -S
import os, re, sys
if "-dumpversion" in sys.argv: print("14"); sys.exit()
if sys.argv[1:2] and sys.argv[1].startswith("-print-file-name="): print(sys.argv[1][17:]); sys.exit()
DROP = re.compile({DROP.pattern!r}); a = [x for x in sys.argv[1:] if not DROP.fullmatch(x)]
link = "-shared" in a; cxx = {cxx} or link
if link: a = [x for x in a if x != "-shared"]; a.sort(key=lambda x: not x.endswith({first or "none"!r})); a = ["-shared", "-Wl,-Bsymbolic", "-Wl,--version-script={work}/papp.map", "-Wl,-soname,app.papp"] + {objs!r} + a + ["-lm"{"" if debug else ', "-s"'}]
c = [{exe!r}, "c++" if cxx else "cc"] + {zig[4:]!r} + ["-fno-sanitize=undefined", "-Wno-everything", "-ffile-prefix-map={os.path.expanduser('~')}/="] + ([] if link else ["-fPIC"]) + a
os.execv(c[0], c)
"""
        p = os.path.join(work, n)
        with open(p, "w") as f:
            f.write(t.replace("#!/usr/bin/env python3 -S", "#!" + sys.executable + " -S"))
        os.chmod(p, 0o755)
    for n in ("ar", "ranlib"):
        p = os.path.join(work, "lr" + n)
        with open(p, "w") as f:
            f.write(f'#!/bin/sh\nexec {shlex.quote(exe)} {n} "$@"\n')
        os.chmod(p, 0o755)


def build(name):
    e = EMUS[name]
    out = os.path.join(os.environ.get("PAPP_OUT") or os.path.join(ROOT, "build", "apps"), name)
    work = os.path.join(out, "obj")
    os.makedirs(work, exist_ok=True)
    d = fetch(e)
    patch(name, e, d)
    debug = bool(os.environ.get("EMU_DEBUG"))
    bin_ = os.path.join(d, ".papp-tools")                # always the same place: CMake remembers its compiler
    os.makedirs(bin_, exist_ok=True)
    tools(bin_, host(name, e, work), debug, e.get("first"))
    t = {k: os.path.join(bin_, v) for k, v in dict(CC="lrcc", CXX="lrc++", AR="lrar", RANLIB="lrranlib").items()}
    flags = " ".join(["-O2"] + e.get("cflags", []))
    lib = os.path.join(d, e["out"])
    mark = os.path.join(d, ".papp-flags")
    if "cmake" not in e and (open(mark).read() if os.path.exists(mark) else flags) != flags:
        subprocess.run("find . -name '*.o' -delete", shell=True, cwd=d)
    open(mark, "w").write(flags)
    if "cmake" in e:
        b = os.path.join(d, "build-papp")
        lib = os.path.join(b, e["out"])
        os.makedirs(b, exist_ok=True)
        tc = os.path.join(bin_, "toolchain.cmake")
        with open(tc, "w") as f:
            f.write("set(CMAKE_SYSTEM_NAME Linux)\nset(CMAKE_SYSTEM_PROCESSOR aarch64)\nset(CMAKE_C_COMPILER %s)\nset(CMAKE_CXX_COMPILER %s)\nset(CMAKE_ASM_COMPILER %s)\nset(CMAKE_AR %s CACHE FILEPATH \"\")\nset(CMAKE_RANLIB %s CACHE FILEPATH \"\")\n"
                    "set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)\nset(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)\nset(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)\nset(CMAKE_FIND_ROOT_PATH %s)\n"
                    % (t["CC"], t["CXX"], t["CC"], t["AR"], t["RANLIB"], os.path.join(HERE, "sysroot")))
        opt = "-O3 -DNDEBUG"
        inc = f"-I{SDK}/include -I{HERE}/include"
        run(["cmake", "-S", d, "-B", b, "-DCMAKE_TOOLCHAIN_FILE=" + tc, "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_C_FLAGS=" + inc, "-DCMAKE_CXX_FLAGS=" + inc, "-DCMAKE_C_FLAGS_RELEASE=" + opt, "-DCMAKE_CXX_FLAGS_RELEASE=" + opt]
            + [f"-D{k}={v}" for k, v in e["cmake"].items()], stdout=subprocess.DEVNULL)
        if os.path.exists(lib):
            os.remove(lib)
        run(["cmake", "--build", b, "-j", str(e.get("jobs", 10))] + (["--target", e["target"]] if "target" in e else []), stdout=subprocess.DEVNULL)
    else:
        if os.path.exists(lib):
            os.remove(lib)
        env = dict(os.environ, CFLAGS=flags + f" -I{SDK}/include", CXXFLAGS=flags + f" -I{SDK}/include", LDFLAGS="")
        run(["make", "-s", "-j10"] + e["make"] + [f"{k}={v}" for k, v in t.items()] + ["LD=" + t["CXX"]], cwd=d, env=env, stdout=subprocess.DEVNULL)
    papp = os.path.join(out, name + ".papp")
    shutil.copyfile(lib, papp)
    icon = os.path.join(ROOT, "core", "icons", f"emu.{name}.png")
    if os.path.exists(icon):
        shutil.copyfile(icon, os.path.join(out, "icon.png"))
    if not papp_check.report(papp, "arm64"):
        sys.exit(1)
    print(f"{name}: {papp} ({os.path.getsize(papp):,} B)", flush=True)


if __name__ == "__main__":
    if sys.argv[1:2] == ["--test"]:                      # the host with a core of our own, for tests: --test <core.c> [gl]
        w = os.path.join(os.environ["PAPP_OUT"], "test-cfg" + (gl := "gl" if "gl" in sys.argv[3:] else ""))
        os.makedirs(w, exist_ok=True)
        with open(os.path.join(w, "emu_cfg.h"), "w") as h:
            h.write(config("test" + gl, dict(gl=int(bool(gl)), keep=int(bool(gl)), name="Test Emulator", ext=".tst", roots=["none", "test"], stick=1, xy_menu=1, state_ext=".state", opts=dict(test_speed="fast", test_colour="pink")), {} if gl else {"slug": "The Slug: \"Test\" 1"}))
        sys.exit(subprocess.run([sys.executable, os.path.join(SDK, "tools", "papp_build.py"), "--name", "test" + gl, "--src", os.path.join(HERE, "host.c"), sys.argv[2], "--menu", hex(papp_build.MENU), "--inc", w, HERE]).returncode)
    for n in sys.argv[1:] or EMUS:
        build(n)
