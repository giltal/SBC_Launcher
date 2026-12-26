"""The emulators that are libretro cores: what build.py and host.c need to know about each. The versions are those that
giltal/RetroArch-PI pins (32688c5); so are the options, where they were measured there."""
LR = "https://github.com/libretro/"
EMUS = {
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
    "arcade": dict(name="Arcade", src="mame2003plus", git=(LR + "mame2003-plus-libretro", "7c1aba12a23fcb8dcd3ca23b6593a84399133e59"), make=["platform=unix"], cflags=["-fcommon"], out="mame2003_plus_libretro.so", ext=".zip",
                   roots=["arcade", "mame"], license="MAME (non-commercial)", stick=1, help="The game file must be one for MAME 2003-Plus, with its usual name.",
                   opts={"mame2003-plus_skip_disclaimer": "enabled", "mame2003-plus_skip_warnings": "enabled"}),
    "n64": dict(name="Nintendo 64", src="paralleln64", git=(LR + "parallel-n64", "334998e6129debe50f7ef9c5cd1e995460ae2da8"), make=["platform=unix", "ARCH=aarch64", "HAVE_NEON=1", "FORCE_GLES=1"], patches="libretro-paralleln64",
                cflags=["-DARM_FIX", "-DUSE_SSE2NEON"], first="linkage_aarch64.o", out="parallel_n64_libretro.so", ext=".z64,.n64,.v64", roots=["n64"], license="GPL-2.0", gl=1,
                opts={"parallel-n64-cpucore": "dynamic_recompiler", "parallel-n64-gfxplugin": "rice", "parallel-n64-gfxplugin-accuracy": "low", "parallel-n64-rspplugin": "hle", "parallel-n64-screensize": "640x480",
                      "parallel-n64-framerate": "original", "parallel-n64-audio-buffer-size": "2048", "parallel-n64-send_allist_to_hle_rsp": "enabled", "parallel-n64-astick-sensitivity": "100", "parallel-n64-astick-deadzone": "5"}),
    "dc": dict(name="Dreamcast", src="flycast", git=("https://github.com/flyinghead/flycast", "v2.7"), patches="libretro-flycast", cmake=dict(LIBRETRO="ON", BUILD_SHARED_LIBS="OFF", USE_GLES2="ON", USE_VULKAN="OFF",
               USE_OPENMP="OFF", USE_BREAKPAD="OFF", USE_LUA="OFF", USE_DISCORD="OFF", USE_HOST_LIBZIP="OFF"), out="flycast_libretro.so", ext=".chd,.gdi,.cdi,.cue,.m3u", roots=["dc", "dreamcast"], license="GPL-2.0", gl=1,
               opts=dict(reicast_internal_resolution="640x480", reicast_threaded_rendering="enabled", reicast_auto_skip_frame="some", reicast_enable_dsp="disabled", reicast_anisotropic_filtering="off", reicast_hle_bios="disabled")),
    "psp": dict(name="PSP", src="ppsspp", git=("https://github.com/hrydgard/ppsspp", "v1.20.4"), patches="libretro-ppsspp", cmake=dict(LIBRETRO="ON", BUILD_SHARED_LIBS="OFF", USING_GLES2="ON", USING_EGL="OFF", USING_X11_VULKAN="OFF",
                USE_WAYLAND_WSI="OFF", USE_VULKAN_DISPLAY_KHR="OFF", USE_FFMPEG="ON", USE_SYSTEM_FFMPEG="OFF", USE_SYSTEM_LIBPNG="OFF", USE_DISCORD="OFF", USE_MINIUPNPC="OFF", HEADLESS="OFF", UNITTEST="OFF"),
                out="lib/ppsspp_libretro.so", ext=".iso,.cso,.pbp,.chd", roots=["psp"], license="GPL-2.0", gl=1, square=1,
                opts=dict(ppsspp_cpu_core="JIT", ppsspp_internal_resolution="480x272", ppsspp_texture_anisotropic_filtering="disabled", ppsspp_auto_frameskip="enabled", ppsspp_frameskip="2", ppsspp_button_preference="Cross")),
}
