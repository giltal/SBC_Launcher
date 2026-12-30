"""The emulators that are libretro cores: what build.py and host.c need to know about each. The versions are those that
giltal/RetroArch-PI pins (32688c5); so are the options, where they were measured there."""
LR = "https://github.com/libretro/"
# Where the P4's own emulator was until 2026-12-28 (docs/EMULATOR_COMPARISON.md). Versions of that day, not RetroArch-PI's, which are from 2018. ".state": the
# P4's saves are called .sav and are in another format; they stay as they are. No .zip: the picker looks inside, these cores go by the file type.
# legal: the licence wants its text to go along with the program; the file in the core's source. None of these may be sold or be part of something that is.
GPX = dict(src="genesisplusgx", git=(LR + "Genesis-Plus-GX", "5d0164bc3f6795c84bc1f0035554743d14604acc"), make=["-f", "Makefile.libretro", "platform=unix"], out="genesis_plus_gx_libretro.so",
           license="Genesis Plus GX (non-commercial)", legal="LICENSE.txt", stick=1, state_ext=".state")
GAMBATTE = dict(src="gambatte", git=(LR + "gambatte-libretro", "5ab5012179b54dd2f8c142f324d3e714c98cecac"), make=["platform=unix"], out="gambatte_libretro.so", license="GPL-2.0", stick=1, xy_menu=1,
                by_label=1, state_ext=".state")
EMUS = {
    "nes": dict(name="NES", src="fceumm", git=(LR + "libretro-fceumm", "61d40c753596cea0895701c3a8d27c50714b21b3"), make=["-f", "Makefile.libretro", "platform=unix"], out="fceumm_libretro.so", ext=".nes",
                roots=["nes"], license="GPL-2.0", stick=1, xy_menu=1, by_label=1, state_ext=".state"),
    "snes": dict(name="SNES", src="snes9x", git=(LR + "snes9x", "af870e0e46e02c64818d02db221040cc06d4aafc"), make=["-C", "libretro", "platform=unix"], out="libretro/snes9x_libretro.so", ext=".smc,.sfc",
                 roots=["snes"], license="Snes9x (non-commercial)", legal="LICENSE", stick=1, state_ext=".state"),
    "genesis": dict(GPX, name="Genesis", ext=".md,.gen,.bin,.smd", roots=["gen", "genesis"]),
    "sms": dict(GPX, name="Master System", ext=".sms", roots=["sms", "mastersystem"], xy_menu=1, by_label=1),
    "gg": dict(GPX, name="Game Gear", ext=".gg", roots=["gg", "gamegear"], xy_menu=1, by_label=1),
    "pce": dict(name="PC Engine", src="pcefast", git=(LR + "beetle-pce-fast-libretro", "2e08e70fdb558ad865b738d48ffab5b03c4716e7"), make=["platform=unix"], out="mednafen_pce_fast_libretro.so", ext=".pce",
                roots=["pce"], license="GPL-2.0", stick=1, xy_menu=1, by_label=1, state_ext=".state"),
    "a26": dict(name="Atari 2600", src="stella2023", git=(LR + "stella2023", "ca34413ccc6bd684013f2befff3d108ca1e51821"), make=["-C", "src/os/libretro", "platform=unix"],
                out="src/os/libretro/stella2023_libretro.so", ext=".a26,.bin,.zip", roots=["a26", "atari2600"], license="GPL-2.0", stick=1, xy_menu=1),
    "gba": dict(name="Game Boy Advance", src="gpsp", git=(LR + "gpsp", "d6decfa351b575e2936afebba26d41ec20e4ddcd"), make=["platform=arm64"], out="gpsp_libretro.so", ext=".gba,.zip",
                roots=["gba"], license="GPL-2.0", stick=1, xy_menu=1, by_label=1),
    "sgx": dict(name="SuperGrafx", src="supergrafx", git=(LR + "beetle-supergrafx-libretro", "0d4d96428073f8734e80a2ebc157daa228babe51"), make=["platform=unix", "IS_X86=0"],
                out="mednafen_supergrafx_libretro.so", ext=".pce,.sgx,.zip", roots=["sgx", "pcesupergrafx"], license="GPL-2.0", stick=1, xy_menu=1),
    "psx": dict(name="PlayStation", src="pcsx", git=(LR + "pcsx_rearmed", "da2cb8ecd17fd0932ab6d94774c0522beebce6e3"), make=["-f", "Makefile.libretro", "platform=unix"], patches="libretro-pcsx",
                out="pcsx_rearmed_libretro.so", ext=".cue,.chd,.pbp,.m3u,.iso", roots=["psx"], license="GPL-2.0", stick=0,
                opts=dict(pcsx_rearmed_drc="enabled", pcsx_rearmed_spu_thread="enabled", pcsx_rearmed_gpu_thread_rendering="auto", pcsx_rearmed_frameskip_type="auto", pcsx_rearmed_neon_enhancement_enable="enabled",
                          pcsx_rearmed_show_bios_bootlogo="disabled", pcsx_rearmed_dithering="disabled")),
    "gb": dict(GAMBATTE, name="Game Boy", ext=".gb", roots=["gb"], opts=dict(gambatte_gb_colorization="internal", gambatte_gb_internal_palette="Special 1")),      # green with contrast, near the P4's; "GB - DMG" is murky on a TV
    "gbc": dict(GAMBATTE, name="Game Boy Color", ext=".gbc", roots=["gbc"]),
    "a78": dict(name="Atari 7800", src="prosystem", git=(LR + "prosystem-libretro", "8a88014287c7a01cd568067e5a557d0a2b2a051f"), make=["platform=unix"], out="prosystem_libretro.so", ext=".a78",
                roots=["a78", "atari7800"], license="GPL-2.0", stick=1, xy_menu=1, by_label=1, state_ext=".state"),
    "arcade": dict(name="Arcade", src="mame2003plus", git=(LR + "mame2003-plus-libretro", "7c1aba12a23fcb8dcd3ca23b6593a84399133e59"), make=["platform=unix"], cflags=["-fcommon"], out="mame2003_plus_libretro.so", ext=".zip",
                   roots=["arcade", "mame"], license="MAME (non-commercial)", legal="LICENSE.md", stick=1, names="mame", help="The game file must be one for MAME 2003-Plus, with its usual name."),      # its notice at the start of a game stays: the licence forbids to remove it
    "fba": dict(name="Arcade FBA", src="fbalpha2012", git=(LR + "fbalpha2012", "c1de0e8c43d6560d9232e57ada6bbb8460168b5a"), make=["-C", "svn-current/trunk", "-f", "makefile.libretro", "platform=unix"], patches="libretro-fbalpha2012",
                out="svn-current/trunk/fbalpha2012_libretro.so", ext=".zip", roots=["fba", "neogeo"], license="FB Alpha (non-commercial)", legal="svn-current/trunk/src/license.txt", stick=1, names="fba", help="The game file must be one for FB Alpha 2012, with its usual name; Neo Geo games need neogeo.zip beside them."),
    "n64": dict(name="Nintendo 64", src="paralleln64", git=(LR + "parallel-n64", "334998e6129debe50f7ef9c5cd1e995460ae2da8"), make=["platform=unix", "ARCH=aarch64", "HAVE_NEON=1", "FORCE_GLES=1"], patches="libretro-paralleln64",
                cflags=["-DARM_FIX", "-DUSE_SSE2NEON"], first="linkage_aarch64.o", out="parallel_n64_libretro.so", ext=".z64,.n64,.v64", roots=["n64"], license="GPL-2.0", gl=1, keep=1, clock="full",
                opts={"parallel-n64-cpucore": "dynamic_recompiler", "parallel-n64-gfxplugin": "rice", "parallel-n64-gfxplugin-accuracy": "low", "parallel-n64-rspplugin": "hle", "parallel-n64-screensize": "640x480",
                      "parallel-n64-framerate": "original", "parallel-n64-audio-buffer-size": "2048", "parallel-n64-send_allist_to_hle_rsp": "enabled", "parallel-n64-astick-sensitivity": "100", "parallel-n64-astick-deadzone": "5"}),
    "dc": dict(name="Dreamcast", src="flycast", git=("https://github.com/flyinghead/flycast", "v2.7"), patches="libretro-flycast", cmake=dict(LIBRETRO="ON", BUILD_SHARED_LIBS="OFF", USE_GLES2="ON", USE_VULKAN="OFF",
               USE_OPENMP="OFF", USE_BREAKPAD="OFF", USE_LUA="OFF", USE_DISCORD="OFF", USE_HOST_LIBZIP="OFF"), out="flycast_libretro.so", ext=".chd,.gdi,.cdi,.cue,.m3u", roots=["dc", "dreamcast"], license="GPL-2.0", gl=1, own_pace=1, latency=150,
               opts=dict(reicast_internal_resolution="640x480", reicast_threaded_rendering="enabled", reicast_auto_skip_frame="some", reicast_enable_dsp="disabled", reicast_anisotropic_filtering="off", reicast_hle_bios="disabled")),
    "psp": dict(name="PSP", src="ppsspp", git=("https://github.com/hrydgard/ppsspp", "v1.20.4"), patches="libretro-ppsspp", cmake=dict(LIBRETRO="ON", BUILD_SHARED_LIBS="OFF", USING_GLES2="ON", USING_EGL="OFF", USING_X11_VULKAN="OFF",
                USE_WAYLAND_WSI="OFF", USE_VULKAN_DISPLAY_KHR="OFF", USE_FFMPEG="ON", USE_SYSTEM_FFMPEG="OFF", USE_SYSTEM_LIBPNG="OFF", USE_DISCORD="OFF", USE_MINIUPNPC="OFF", HEADLESS="OFF", UNITTEST="OFF"),
                out="lib/ppsspp_libretro.so", ext=".iso,.cso,.pbp,.chd", roots=["psp"], license="GPL-2.0", gl=1, square=1, clock="full",
                opts=dict(ppsspp_backend="opengl", ppsspp_cpu_core="JIT", ppsspp_internal_resolution="480x272", ppsspp_texture_anisotropic_filtering="disabled", ppsspp_auto_frameskip="enabled", ppsspp_frameskip="2", ppsspp_button_preference="Cross")),
}
