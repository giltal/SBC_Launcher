# ROCK 2F facts

Only output from the real board counts here. For each item: the exact command, the raw output, a
one-line conclusion, the date and the image it ran on.

S0 to S5 are measured. What the design assumes from documentation and source code is in the
"ROCK 2F" section of `architecture.html`.

## S0 boot: per-stage times, kernel, U-Boot, Mesa, idle memory

2026-12-25, dev image of commit 8af4b27 (`sdcard.img` sha256 0eb3b89e...), 2 GB board, SanDisk card, 1080p TV,
USB Ethernet. No serial cable.

**It boots to a shell with HDMI on, and SSH works over USB Ethernet.** `cat /proc/version /proc/meminfo`, `cat /proc/cmdline`:

    Linux version 6.1.118 (giltal@AutoMate) (aarch64-buildroot-linux-gnu-gcc.br_real (Buildroot -gfdd5941e) 14.4.0, GNU ld (GNU Binutils) 2.46.1) #2 SMP Thu Dec 24 23:27:34 IST 2026
    MemTotal:        2026756 kB
    MemFree:         1908820 kB
    MemAvailable:    1912972 kB
    androidboot.fwver=ddr-v1.14-c097eb3447,bl31-v1.21,uboot-12/24/2026

**Times.** `dmesg`; its clock already stands at about 3.5 s when the kernel starts. One boot, untuned, no figure for U-Boot alone:

    [   10.609705] mmc0: new ultra high speed SDR104 SDHC card at address aaaa
    [   11.127601] VFS: Mounted root (squashfs filesystem) readonly on device 179:2.
    [   11.839198] userspace ready at 8.08 s
    [   16.740489] sbc: eth0 has address 10.100.102.76

The display driver takes about 5.5 s of this: `initcall_debug` in the diagnostic start-up gave 5524053 us for
`rockchip_drm_init`, with `dwhdmi-rockchip ff8d0000.hdmi: ddc read failed` five times, once a second. Look at this
first when tuning.

**Idle memory**, `free -m` over SSH: 1979 MB total, 83 MB used. With `mem=1G`: see the stand-ins below.

**Card.** SanDisk SC32G: SDR104, 600 MB read in 10 s, 144 MB written and read back correctly, no errors.
Another card (manfid 0x000011, oemid 0x1111, empty name) stopped answering on the same board and image
(`mmc0: card never left busy state`, `mmcblk0: recovery failed!`). The plain image never started from it. Use a known brand.

**Seen, not fixed.** `rtl_nic/rtl8153b-2.fw` is missing; the adapter works without it. wlan0 exists; no connection tried.

## Stand-ins for the two open gate items

2026-12-25, same image, card and TV as S0. They do not replace a 1 GB board or a serial log.

**Boot stages**, seconds on the kernel clock, from `dmesg` after a `reboot` command (warm starts, untuned):

| Stage reached | Run 1 | Run 2 | Run 3 | With `mem=1G` |
|---|---|---|---|---|
| kernel starts (`Booting Linux`) | 3.45 | 3.46 | 3.45 | 3.45 |
| display driver starts | 4.81 | 4.81 | 4.81 | 4.77 |
| console on HDMI | 10.31 | 10.31 | 10.30 | 10.27 |
| root mounted | 11.06 | 11.07 | 11.06 | 11.03 |
| `/sbin/init` | 11.08 | 11.08 | 11.07 | 11.04 |
| start-up scripts done | 11.79 | 11.78 | 11.78 | 11.74 |
| network address | 16.97 | 16.36 | 16.62 | 16.33 |

- The clock shows the same 3.45 s at the first line after every restart, so it seems to count from the chip's reset:
  then boot ROM, SPL and U-Boot together take 3.45 s. Only a serial log can confirm and split that, or time a cold start.
- **5.5 s of 11.8 s go to the display driver**, with five `ddc read failed` one second apart in every start.
- SSH answered 21 to 22 s after the restart command, shutdown included.

**Where the 5 s go**, one start with `extraargs=ftrace=function ftrace_filter=dw_hdmi_i2c_xfer trace_options=func_stack_trace`
(times count from the kernel's start): five reads begin at 1.369, 2.402, 3.436, 4.469 and 5.502 s, all from

    drm_do_probe_ddc_edid <- drm_probe_ddc <- drm_get_edid <- handle_plugged_change <- dw_hdmi_bridge_atomic_enable

So the driver reads the TV's data once more just after it switched the output on, and the TV does not answer then. The reads
before (1.10 to 1.31 s) and after (7.06 s) all work, in 0.1 s. Fixed by `os/board/rock2f/linux-patches/0001-*`.

**Idle memory with `extraargs=mem=1G`** in `sbc.env`, `free -m` over SSH 32 s after the kernel started:

                  total        used        free      shared  buff/cache   available
    Mem:            975          81         853           8          41         871

The kernel keeps 49 MB of the 1024 for itself before `total`; so 153 MB are not available to apps, by the strictest count
(1024 - 871). S2's test still ran at 60.04 frames per s, 0 missed, with 90 MB used. Without the limit: 1979 total, 83 used.

## S1 GPU: lima, glmark2 with GPU clock, planes with formats and scaling limits

2026-12-25, same image, card and TV as S0.

**lima draws on the Mali-450, at 60 fps in 1080p for simple scenes, with no GPU error in the kernel log.** On the TV,
limited by its 60 Hz, `glmark2-es2-drm -b texture:duration=6 -b shading:duration=6:shading=phong
-b desktop:duration=6:effect=shadow -b jellyfish:duration=6`:

    [texture] duration=6: FPS: 60 FrameTime: 16.687 ms
    [shading] duration=6:shading=phong: FPS: 60 FrameTime: 16.695 ms
    [desktop] duration=6:effect=shadow: FPS: 60 FrameTime: 16.669 ms
    [jellyfish] duration=6: FPS: 48 FrameTime: 21.222 ms

Not limited, `glmark2-es2-drm --off-screen -s 800x600 -b :duration=2` (the DRM build ignores `-s`: this is 1920x1080):

    GL_RENDERER:    Mali450
    GL_VERSION:     OpenGL ES 2.0 Mesa 26.2.8
    Surface Size:   1920x1080 fullscreen
    [build] use-vbo=false: FPS: 123 FrameTime: 8.130 ms
    [build] use-vbo=true: FPS: 128 FrameTime: 7.847 ms
    [texture] texture-filter=nearest: FPS: 93 FrameTime: 10.788 ms
    [texture] texture-filter=linear: FPS: 97 FrameTime: 10.361 ms
    [texture] texture-filter=mipmap: FPS: 93 FrameTime: 10.773 ms
    [shading] shading=gouraud: FPS: 105 FrameTime: 9.594 ms
    [shading] shading=blinn-phong-inf: FPS: 86 FrameTime: 11.643 ms
    [shading] shading=phong: FPS: 57 FrameTime: 17.664 ms
    [shading] shading=cel: FPS: 45 FrameTime: 22.323 ms
    [bump] bump-render=high-poly: FPS: 48 FrameTime: 21.200 ms
    [bump] bump-render=normals: FPS: 92 FrameTime: 10.884 ms
    [bump] bump-render=height: FPS: 76 FrameTime: 13.209 ms
    [effect2d] kernel=0,1,0;1,-4,1;0,1,0;: FPS: 21 FrameTime: 47.788 ms
    [effect2d] kernel=1,1,1,1,1;1,1,1,1,1;1,1,1,1,1;: FPS: 6 FrameTime: 171.340 ms
    [pulsar] light=false:quads=5:texture=false: FPS: 124 FrameTime: 8.072 ms
    [desktop] blur-radius=5:effect=blur:passes=1:separable=true:windows=4: FPS: 14 FrameTime: 72.905 ms
    [desktop] effect=shadow:windows=4: FPS: 55 FrameTime: 18.379 ms
    [buffer] columns=200:interleave=false:update-dispersion=0.9:update-fraction=0.5:update-method=map: FPS: 53 FrameTime: 18.965 ms
    [buffer] columns=200:interleave=false:update-dispersion=0.9:update-fraction=0.5:update-method=subdata: FPS: 55 FrameTime: 18.350 ms
    [buffer] columns=200:interleave=true:update-dispersion=0.9:update-fraction=0.5:update-method=map: FPS: 64 FrameTime: 15.692 ms
    [ideas] speed=duration: FPS: 49 FrameTime: 20.659 ms
    [jellyfish] <default>: FPS: 34 FrameTime: 29.596 ms
    Error: SceneTerrain requires Vertex Texture Fetch support, but GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS is 0
    [terrain] <default>: Unsupported
    [shadow] <default>: FPS: 38 FrameTime: 26.533 ms
    [refract] <default>: FPS: 8 FrameTime: 126.460 ms
    [conditionals] fragment-steps=0:vertex-steps=0: FPS: 89 FrameTime: 11.236 ms
    [conditionals] fragment-steps=5:vertex-steps=0: FPS: 50 FrameTime: 20.340 ms
    [conditionals] fragment-steps=0:vertex-steps=5: FPS: 93 FrameTime: 10.835 ms
    [function] fragment-complexity=low:fragment-steps=5: FPS: 63 FrameTime: 15.874 ms
    [function] fragment-complexity=medium:fragment-steps=5: FPS: 40 FrameTime: 25.102 ms
    [loop] fragment-loop=false:fragment-steps=5:vertex-steps=5: FPS: 64 FrameTime: 15.712 ms
    [loop] fragment-steps=5:fragment-uniform=false:vertex-steps=5: FPS: 63 FrameTime: 16.057 ms
    [loop] fragment-steps=5:fragment-uniform=true:vertex-steps=5: FPS: 37 FrameTime: 27.212 ms
    glmark2 Score: 63

43 to 49 degrees C, memory clock 1056 MHz throughout.

**The GPU runs at 498 MHz, not 800.** Under load:

    devfreq/ff700000.gpu/cur_freq   800000000
    clk/aclk_gpu_mali/clk_rate      498000000
    clk/scmi_clk_gpu/clk_rate       300000000   (enable count 0)

In the vendor `rk3528.dtsi` both lima clocks are `ACLK_GPU_MALI`; nothing switches to the fast clock, so devfreq
reports a rate that is never reached. The published 399 was at 800x600: 1080p has 4.3 times the pixels. Leave
the clock alone until the Phase 2 stress test (known freeze risk).

**No vertex texture fetch** (`GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS is 0`): ES 2.0 apps must not use it.

**Planes: three can reach HDMI, not the four the design lists, and Esmart1 is not one of them.** `modetest -M rockchip -p`:

| id | Name | Type | CRTC mask | zpos | Max output | Plain RGB565 (RG16) |
|---|---|---|---|---|---|---|
| 57 | Esmart0-win0 | primary | 1 | 0-5 | 4096 | yes |
| 73 | Esmart2-win0 | cursor | 1 | 0-5 | 2048 wide | yes |
| 99 | Esmart3-win0 | overlay | 0, unusable | 0-5 | 2048 wide | yes |
| 115 | Cluster0-win0 | overlay | 1 | 0-5 | 4096 | listed; not shown yet |

All have `SCALE_RATE` 8, alpha and pixel blend mode. `dmesg`:

    [drm] failed to init overlay plane Esmart1-win0
    [drm] Esmart3-win0(possible_vp_mask = 0x00000002) has no possible crtcs

The design puts menus on Esmart1. S3 must try Esmart2 (the kernel calls it a cursor) and Cluster0 instead.
## S2 frame path: unprivileged process draws, another shows it

2026-12-25, same image, card and TV as S0. Programs: `spikes/s2_frame_path`.

**It works: `draw`, running as nobody, draws 640x480 RGB565 with the GPU; `show` alone controls the display and scales
the frames to 1440x1080 on Esmart0. 10 minutes at 60 Hz without a missed or unfinished frame.** `./show 600 1 25 0`:

    draw: uid 65534, become master: Permission denied, switch display off: Permission denied
    draw: Mali450, fences to pass on: yes, using explicit
    show: buffer 0: 640x480 RG16 stride 1280 modifier 0
    show: 1920x1080 60 Hz, 640x480 scaled to 1440x1080 by plane 57
    RESULT 600.0 s, 35998 shown (60.00 per s), first second missed 0, later missed 0, wrong corners 0, out of order 0, failed commits 0, fences 35999
    RESULT frame time 16.615 to 16.731 ms, CPU show 1.8 %, draw 8.2 %, memory show 1860 KB, draw 19956 KB

`dmesg` stayed empty, 47 to 48 degrees C, no memory lost. Seen by the owner on the TV: straight bar, smooth, right colours, no flicker.

"Wrong corners" counts frames whose number was not in all four corners at the moment they appeared. The check works:
with every 50th frame spoiled on purpose it counted 7 in 361.

- **Fences:** with too much work for 60 fps, explicit and implicit fences both gave late frames, never unfinished ones.
- **GBM uses four buffers** here, not the three of the design: 2.4 MB instead of 1.8 MB.
- The app needs read and write access to `card0` and lima's render node. `show` must be the display master before it starts.
## S3 planes: scaling, menu overlay, frozen app

2026-12-25, same image, card and TV as S0. Programs: `spikes/s3_planes`.

**A 1280x720 menu with alpha, scaled 1.5x, opens over the frozen 640x480 game, scaled 2.25x, without a missed picture.
It works on Esmart2 and on Cluster0.** `./menu Esmart2-win0 3 5` and `./menu Cluster0-win0 2 5`:

    menu: game on plane 57, menu on plane 73 (Esmart2-win0)
    RESULT Esmart2-win0: opened 3 times, 936 menu pictures, missed: menu 0, game 0; frozen game moved 0, its picture changed 0; frames lost over a pause 0; failed commits 0
    RESULT freezing took at most 0.30 ms, first new game picture at most 32.6 ms after resuming
    menu: game on plane 57, menu on plane 115 (Cluster0-win0)
    RESULT Cluster0-win0: opened 2 times, 624 menu pictures, missed: menu 0, game 0; frozen game moved 0, its picture changed 0; frames lost over a pause 0; failed commits 0
    RESULT freezing took at most 0.27 ms, first new game picture at most 32.6 ms after resuming

`dmesg` stayed empty. The game was frozen with `cgroup.freeze`. The owner, after watching both: "I saw the rolling cube and on
top of it a menu". No fault reported.

**Scaling stops at exactly 8x**, as designed. `./scale` asks the driver without showing anything; the answers were the
same for RGB565, XRGB8888 and ARGB8888 on Esmart0, Esmart2 and Cluster0:

    240x135>1920x1080 ok                                  (8x)
    236x133>1920x1080 Numerical result out of range       (8.1x)
    160x102>1694x1080 Numerical result out of range       (10.6x, the Lynx case)
    160x102>1280x816 ok
    1920x1080>240x135 ok                                  (down to 1/8)

Esmart3 refused everything (`Invalid argument`).
## S4 loader on real arm64

2026-12-25, same image as S0. The loader and apps of `tests/host/run.sh` (built with ziglang for glibc 2.36), copied to `/tmp`.

**Every case behaves as in the emulator, and starting an app takes 2 ms.** `./lx-run hello.arm64.papp ctor.arm64.papp`:

    == hello: exit 0 signal 0
    == crash: exit -1 signal 11
    == after crash: exit 0 signal 0
    == loop, asked to stop: exit 7 signal 0
    == hang, forced: exit -1 signal 9
    == C++ constructors + GL table: exit 0 signal 0
    == missing required interface: exit 125 signal 0
    == 200 launches: 0 failures, 2.0 ms each
    == shared frame buffer from app process: ok

The same results with the loader built by Buildroot's compiler: 1.9 ms each. So apps built with ziglang run under a loader
built with the image's compiler. `dmesg` stayed empty and no process was left.

- **The 2 ms** cover fork, `dlopen` and running a 67 KB app from RAM, not a separate loader program or the card.
- **A crashing app loses its last log lines**: "crashing on purpose" never came out, because the prototype buffers its
  output. In lx-run each line must leave the process at once.
- **The GPU table is a stand-in** in this prototype; real GL from an app comes in Phase 2.

**Core ranking** (`prototypes/cpu_rank`) on the real chip agrees with the simulated one:

    ROCK2F: 4 cores, perf 0xf eff 0; order: 0->cpu0(d03) 1->cpu1(d03) 2->cpu2(d03) 3->cpu3(d03)
## S5 OpenGL 2.1: Mesa against gl4es

2026-12-25, same image, card and TV as S0. Program: `spikes/s5_gl21`; gl4es 1.1.7 at commit afa2a34, on our ES 2.0 context.
Milliseconds per 640x480 frame without waiting for the display, 150 frames each, second of two runs (they agree within 5 %).
Nearly all of it is CPU time.

| Part | Mesa | gl4es |
|---|---|---|
| world: 1280 separate `GL_POLYGON`s, two textures | 24.2 | **2.9** |
| the same world as `GL_TRIANGLES` | **2.4** | 3.6 |
| the same polygons, another texture for each | **43.9** | 67.8 |
| models: 96 triangle strips | 2.6 | **2.4** |
| particles: 600 blended, alpha-tested triangles | **1.1** | 1.6 |
| lit: display lists, 2 lights, fog | **1.1** | 4.3 |
| chrome: vertex arrays, sphere mapping | **0.85** | 0.93 |
| hud: `glPushAttrib`, quads, line loop | **0.82** | 0.89 |
| everything, with the world as polygons | 32.9 | **9.0** |

- **One draw call costs about 19 us in Mesa**, and about 34 us with a texture change; gl4es needs 53 us for the latter.
  gl4es is far ahead only where it can merge neighbouring polygons. Mesa does not merge `GL_POLYGON`.
- **Budget: at 60 Hz, 480 texture changes with a draw already fill a whole frame on Mesa.** Games must sort by texture.
- **The pictures match.** No part has more than 0.22 % of its pixels differing by over 16 of 255, or more than a few pixels
  over 64. No GL error in either. Compared by program and by eye.
- `LIBGL_BATCH=100` changed nothing.
- Mesa cannot write its shader cache (`Failed to create /root/.cache`): the root is read-only. The cache needs a place on p3.

On the TV through S2's `show`, 8 s each:

    mesa,  world as polygons    30.96 per s, draw 100.0 % CPU, 16216 KB
    gl4es, world as polygons    59.95 per s, 0 missed, draw 62.9 % CPU, 24884 KB
    mesa,  world as triangles   60.01 per s, 0 missed, draw 43.7 % CPU, 14700 KB
    gl4es, world as triangles   59.97 per s, 0 missed, draw 72.1 % CPU, 25072 KB

**Chosen by the owner: Mesa by default, gl4es as an option per game.** This goes with the rule that apps send polygons as triangles. A game that cannot be changed and sends
many `GL_POLYGON`s is the one case for gl4es. Not measured: a real game, shaders written in GLSL 1.20.

## Phase 1, first slice: lx-core and lx-run with SYS, MEM, FS, THRD, DISP

2026-12-25, the dev image of S0, programs run from `/tmp`. `tests/board/run.sh`: 0 failed. The kernel log held only the
memory-limit kill that the test asks for.

    PASS gfx_demo (P4) 320x240 fit: 60.7 fps            (also integer, stretch, none; pictures checked from screenshots)
    PASS gfx_demo (P4) 160x102 fit: 60.8 fps            (above the 8x limit: lx-run doubles the pixels)
    PASS the memory limit ends only the app, at 688 MB
    PASS 1000 launches with crash, hang and leak, 0 wrong; launcher memory 9860 -> 9860 KB, descriptors 7 -> 7, 46 ms each

The 46 ms include the hang cases, which wait 20 ms before they are killed. fps counts what the app presents, so the
start (three free buffers) puts it slightly above 60. Core pinning: threads asked onto core 0 and 1 were seen only there.

### Sound and input

2026-12-25, same image. HDMI sound is `hw:rockchiphdmi0`: stereo, 32 to 48 kHz, S16/S24/S32. The codec is `hw:rk3528acodec`
(8 to 192 kHz), not tried. `tests/board/run.sh`: 52 checks, 0 failed.

    sound: hw:rockchiphdmi0, period 240, buffer 1440 frames
    44100 Hz stereo S16: measured 44105.3 Hz (+0.01%), queued 4410/4410, underruns 0
    PASS 8 busy programs on the board: the output broke off 0 times      <- no load at all: see "The launcher in the image"
    PASS 1200 launches with crash, hang and leak, 0 wrong; launcher memory 11052 -> 11052 KB, descriptors 14 -> 14, 42 ms each

8BitDo Ultimate 2C with its receiver: USB 2dc8:310a (301c "IDLE" while the pad is off). Its interface 0 is Xbox 360 style
(ff/5d/01), but kernel 6.1's xpad does not know the number, so only a keyboard and a mouse appear until xpad is told:

    lx-core: input: an Xbox style pad the kernel does not know, 2dc8:310a: given to xpad
    lx-core: input: it is player 1, driver xpad

Checked with devices made by uinput: Xbox pad with rumble, DualShock with motion sensors, keyboard, mouse, unplugging.
The owner listened on the TV and pressed every button of the 8BitDo pad: clean sound, all 14 in the right place.

### Doom

2026-12-25, same image, P4 source, `doom1.wad`. `ONLY=doom tests/board/run.sh ...`:

    PASS Doom (P4): music plays in the level (level 0.051), sound lost 0 times
    PASS Doom (P4): a new game starts, 34.7 pictures a second
    PASS Doom (P4): save, walk away (7% alike), load (100% alike)
    PASS Doom (P4): takes 12% of a core

35 is the game's own speed. Without `v1_doom_time` it took a whole core.
### Tools over the network

2026-12-25, same image, USB Ethernet, from a Windows PC. `tests/devlink.py`, then Doom while 4 MB files are uploaded:

    3 MB: 7.3 MB/s to it, 5.5 MB/s back
    gfx_demo: 59.9 frames/s on the screen, 0.0 replaced before they were shown, 32.9 ms from present to screen
    doom alone       35.2 fps, 8.5 ms, sound lost 0
    while uploading  35.2 fps, 8.2 ms, sound lost 0

gfx_demo keeps two pictures waiting, hence 33 ms.
The kernel log of the first slice, searched for errors from boot on: only the memory-limit kill.

### The launcher in the image

2026-12-25, image of commit d99a7c6, same board and TV, newly flashed 32 GB card. Seconds on the kernel clock, `dmesg`:

| Stage reached | First start (cold) | Restart 1 | Restart 2 | Restart 3 | Image before |
|---|---|---|---|---|---|
| kernel starts | 3.68 | 3.45 | 3.45 | 3.45 | 3.45 |
| `/sbin/init` | 5.47 | 5.24 | 5.25 | 5.25 | 11.08 |
| **first picture of lx-core** | **5.74** | **5.53** | **5.53** | **5.51** | - |
| start-up scripts done | 7.10 | 6.15 | 6.16 | 6.17 | 11.79 |
| network address | 38.6 | 10.9 | 11.8 | 11.8 | 16.4 to 17.0 |

- No `ddc read failed` any more. The 4 s gate is missed by 1.5 s: 3.45 s before Linux, 1.8 s kernel, 0.28 s from init to the picture.
- First start: the link of the USB network adapter dropped (`carrier off` at 28.4 s, `on` at 31.2 s). Not seen in the restarts.
- `/sd`: made on the first start, exFAT, 27.7 GB; mounted again on every restart.
- `tests/board/run.sh`: 88 PASS, 0 failed. The image's own launcher came back afterwards.
- Sound with 8 busy programs: 0.0 idle core seconds in 6 s, broke off 0 times. Runs before this one did not test it: they
  used `timeout`, which the image does not have, so there was no load. The test now measures the load.

## Phase 3: home screen and HOME menu

2026-12-25, same board and TV. The new programs ran from memory on the image of d99a7c6; an image with them is built and passes
the emulator, but was not on the board yet, so the start-up time from power is not measured.

| What | Measured |
|---|---|
| lx-core started to first picture, disk cache emptied | 0.23, 0.19, 0.20 s |
| from there until the apps of the card are shown (8 apps, 6 of them with an icon) | about 0.02 s |
| one press in the home screen, drawing and copying | 2 to 4 ms; a new screen 9 to 14 ms |
| HOME to menu on the screen, `menu_us` of `lx-ctl screen` | 29, 42, 29 ms (Calculator, Clock); 37 ms (selftest) |
| A on a tile to the app's first frame | under 0.1 s (Clock) |
| lx-core, memory and CPU while idle | 26 MB, 0 % |

- The menu plane is 73 (Esmart2), app and home on 57 (Esmart0): `lx-core: ... plane 57, menu on plane 73`.
- `tests/board/run.sh`: 89 PASS, 0 failed.
- P4 apps tried for 1.6 s each, 43 of them: Calculator, Clock, Doom, EPUB Reader, Files, NetSurf, Speedtest and the test programs run. The
  console emulators end at once with exit code 0: they need the file picker (UI v6) or ROMs. Player, camera, network and Bluetooth tests
  say which interface is missing.

## Phase 3: file picker and console emulators

2026-12-25, same board, programs run from memory as above. Games: `tests/tiny_roms.py`, 24 to 32 KB each; they are not a measure for real games.

| What | NES | Game Boy | Master System |
|---|---|---|---|
| tile to file picker | 0.07 s | 0.07 s | 0.08 s |
| pictures per second in the game | 59.9 | 59.9 | 59.9 |
| CPU of the emulator, `top` | 1 % | 0 % | 2 % |
| save, leave, Resume, play on | works | works | works |
| Quit from the HOME menu | ends itself | ended by force after 2 s | ended by force after 2 s |

- Start of lx-core with the new screens, disk cache emptied: 0.20, 0.19, 0.21 s to the first picture, 0.06 s more until the 24 apps of the card are shown
- `tests/board/run.sh`: 89 PASS, 0 failed.
- Settings -> Controller, with a virtual Xbox pad made in the kernel (`vpad press ...`): A and B pressed the other way round are written to
  the card and work that way at once. Not tried yet with a real pad whose buttons are wrong.
- Start at boot, tried by starting lx-core by hand: "Starting Calculator" shown, the app ran 2.68 s after lx-core was started; a second start of
  lx-core stayed on the home screen.
- Wi-Fi: wpa_supplicant 2.12 on `wlan0` (AIC8800, USB) finds networks. `GET_CAPABILITY key_mgmt` lists WPA-PSK and WPA-PSK-SHA256 but not SAE: no WPA3 with this
  driver. Networks with WPA2 and WPA3 should be joined with WPA2 (wpa_supplicant's source drops SAE then; not tried), those with WPA3 alone are shown as not usable.
- Bluetooth: BlueZ 5.87 on `hci0` (AIC8800, USB) finds devices near the board. `/var/lib/bluetooth` is on the read-only system partition, so nothing paired
  was kept; it is now a folder of `/data`.

## Phase 2: OpenGL for apps

2026-12-26, same board, programs run from memory as above. Mesa 26.2.8, `Mali450`, 640x480 RGB565 enlarged by the display.

`gpu_test`: 0 failed. OpenGL ES 2.0 and 2.1 (GLSL 1.20), textures up to 4096, 4 samples, no texture reads in vertex shaders, 32-bit indices work.

`gpu_bench 0.6`: the most work with which 60 frames per second are still reached, each kind alone:

| What | Most at 60 Hz |
|---|---|
| fill, blended, plain colour | 184 million pixels per s: 10 times the whole picture per frame |
| fill, blended, textured | 313 million pixels per s: 17 times |
| triangles, one buffer | 3.4 million per s |
| draw calls | 850 to 900 per frame |
| draw calls, each with another texture | 700 to 750 per frame |
| texture upload, 256x256 RGBA | 189 MB per s |

- **One hour of everything at once: 172,727 frames, no GPU fault, no GL error, nothing in the kernel log.** 47.4 frames per s from the first minute to the
  last (more than a full load on purpose), 47 to 53 degrees C, the GPU at 498 MHz.
- **200 apps killed in the middle of a frame: the next one always drew.** An app killed during its first frames (120 to 150 ms after its
  start) leaves `mmu page fault` and `pp task error` in the kernel log: the GPU was still reading memory that had just gone. lima recovers by itself (`mmu resume`).
- HOME to menu: 25 to 43 ms over a GL picture, 24 to 32 ms over a GPU with too much to do, 26 to 29 ms over a GL app that hangs.
- main() to the first frame 90 ms, 98 ms with no shaders kept from before. `gpu_test` has one small shader: a game with many will gain more.
- A present to the screen takes about 33 ms with interval 1: two frames are always on their way. Interval 2 gives 29.8 frames per s.
- If the driver comes late, an app waits: 2.1 s with a node that opened after 2 s.
- `tests/board/run.sh`: 102 PASS, 0 failed.
- Not seen by a person yet: tearing and colours on the TV. The checks look at screenshots.

## Store

2026-12-26, same board, wired network, programs run from memory as above, the real exFAT card. The list and app came from the PC through an SSH tunnel.

- An app of 21 MB downloaded, checked and in its place in 3.5 to 4.2 s; read back from the card with the cache emptied, its SHA-256 is right.
- Update, start, return to the Store and removal work. An older app is replaced in one step.
- A file from the P4's release on GitHub, over TLS and GitHub's redirect: 0.7 to 1.5 s until it was fetched and refused as not being our list.
- `lx-store` runs as `nobody` with 7 to 9 MB, and only while the Store is open.
- The image grows by 1 MB (libcurl, certificates, lx-store): 61 MB.
- Not tried: power lost while installing. (Wi-Fi: see "Wi-Fi and the Store over it" below.)
- The first four apps for the Store (Doom 1.0.2, Calculator 1.0.0, Clock 2.0.0, Files 1.2.9), as built for it: each starts, draws and ends with exit 0. Their list, signed with a test key, is shown right.
- The list signed by the owner, with the keys as in the image: all four apps installed from it (into a folder in memory), each the signed file, started from the Store and ended with exit 0.
- From GitHub, with the image's own `store.conf`, wired network: the list in 0.5 s, each of the four apps installed (into a folder in memory) in about 1 s, the signed file, started and ended with exit 0.

## The e3d engine on the GPU

2026-12-26, same board, programs run from memory as above.

- 7272 triangles in 49 objects with fog and glow over a painted sky: 60 fps at 400x240, 800x480 and 1200x720, 50 fps at 1600x960.
- Demo show, main scene, all three styles: 60 fps at 1200x720.
- Space Karting: a whole race of two laps, 60.0 fps on average and in the worst second, about 3 ms of the processor a frame for the GPU, the longest 6.8 ms.
  Memory rises from 40 to 50 MB while the track is seen for the first time, then stays.
- With the engine's CPU drawing the same two apps also hold 60 fps, at 400x240.
- Carrot Peak, Cinderhorn, Driftrock, Dustline, Gorgewing, Shardwall, Skyguard, Skyrift, Voidmarch, Whack-a-Mole 3D and the engine's three examples:
  started for 9 seconds each, 60 fps, the picture is right by eye on a screenshot, exit 0. Not played by a person.
- HOME opens its menu over Space Karting in 34 ms.

## Emulators from libretro cores

2026-12-27, same board, wired, programs run from memory, `os/patches/mesa3d` in the GPU driver. Games of the owner, each 40 to 90 s, buttons pressed by a script
and the picture looked at on a screenshot; no person has played them yet. Speed is sound made per second, 100 % is the console's own. "Pictures" are those the
emulator handed over, which for a game that draws fewer itself includes repeats.

| Emulator | Game, scene | Speed | Pictures a second | Processor, of 400 % |
|---|---|---|---|---|
| Atari 2600 | Pitfall | 100 % | 60 | 65 % |
| Game Boy Advance | Castlevania: Aria of Sorrow | 100 % | 60 | 10 % |
| SuperGrafx | Soldier Blade | 100 % | 60 | 25 % |
| PlayStation | Crash Team Racing; Colin McRae Rally 2 (menu); Rockman 8 | 100 % | 60, PAL 50 | 20 to 81 % |
| Nintendo 64 | Mario Kart 64 (race), Super Mario 64, Zelda: Ocarina, Star Fox 64, Wave Race 64, Banjo-Kazooie, Yoshi's Story | 99 to 102 %, less while loading | 60 | 33 to 66 % |
| Arcade (MAME) | Street Fighter II, Super Street Fighter II Turbo, Marvel vs Capcom, Mortal Kombat II, OutRun, The Simpsons, Star Wars, Pac-Man, DonPachi | 100 % | the machine's own, 30 to 60 | 16 to 68 % |
| Arcade (MAME) | **Tekken 3** | **61 to 70 %** | 37 to 42 | 101 %: one thread, as fast as it goes |
| Arcade (FB Alpha) | KOF 98, Metal Slug, Metal Slug 3, Garou, Gururin | 100 % | 59 | 27 to 35 % |
| PSP | Space Invaders Extreme (play) | 100 % | 60 or more | 115 % |
| PSP | Burnout Legends (race) | 93 to 100 % | 22 to 37 | 117 % |
| Dreamcast | Cosmic Smash, Gunbird 2 | sound 100 % | 51 to 60 | 110 % |
| Dreamcast | Jet Grind Radio (street) | 96 to 103 % | 26 to 30 | 155 % |
| Dreamcast | Crazy Taxi 2 (city) | **85 to 89 %** | 36 to 41 | 160 % |
| Dreamcast | **Sega Rally 2** (race) | **45 to 80 %** | 27 to 29 | 130 % |

- Dreamcast's sound runs on a clock of its own and stays even when the game falls behind; the game is then slower, not the sound. The speeds of the last three
  were measured with `reicast_threaded_audio=disabled`, where both run together.
- What the driver patch and Flycast's new buffers do, Jet Grind Radio, same scene: 12.7 pictures a second before, 19.2 with the driver patch, 25.9 with both.
- Mario Kart 64 left alone for 20 minutes: 99.9 % on average, sound gaps only in one stretch of 5 s while it loaded at the start, memory 172 to 183 MB, 48 °C,
  no GPU fault. The other emulators were not run that long.
- Saving and loading from the game menu works on Nintendo 64, PlayStation and Dreamcast (17, 4 and 28 MB).
- The Neo Geo games need a complete `neogeo.zip`. One of the owner's two has only four files; with it Metal Slug 3 and Garou do not start.
- `lima ... mmu page fault` in the kernel's log comes when a game is ended by force in mid-picture. The unpatched driver does it as well, and the GPU carries on.

## Memory while working

2026-12-26. 120 launches in a row: the free memory at the end is that of the start, and so is lx-core's. What shrank during development was the board's `/tmp`, which is
in memory and was filling with the tests' screenshots of 6 MB each; the tests now remove them.

## NES games and the card before the first system update

2026-12-27, the board's own image with the launcher in memory. 30 NES games of the owner started one after another, START pressed twice, a picture of each looked at:
all run at 60 pictures/s; 28 show their game. Castlevania III (mapper 5) and Recca (mapper 4) run without a picture, also after 15 s: a limit of the P4's NES emulator.

`lx-update status` on the board, read only: finds the card and system a. Partition 3 ends at sector 1802240, partition 4 starts at 4194304, sectors 0x7000 to 0x700f are zero.
The gap between holds remains of an earlier system on this card; no partition covers them.

## First system update on the board

2026-12-27, from the image of commit d99a7c6 to version 2026.12.27-0933, unsigned files sent over SSH, card not taken out:

- System b started at the first try, with the board's own U-Boot 2017.09; SSH answered 18 s after the restart was ordered. It was accepted by itself, and is still the one that starts after a second restart.
- `/sd`: the same 417 files, sizes and times before and after. Partitions 1 to 4 kept place, size and id.
- First picture 5.6 s on the kernel clock (5.5 s before).
- With the new system, from its own launcher: Mario Kart 64 99 to 100 % (87 % for 5 s while something was drawn for the first time), Cosmic Smash and Space Invaders Extreme 100 %.
- Not tried on the board: a failed update, a power cut.

## First update over the internet

2026-12-27, version 2026.12.27-0933 to 2026.12.27-1000, signed with the Store key, from the release `system-rock2f` on GitHub, installed by the owner on the TV (Settings, System update):

- System a (partition 2) started at the first try and was accepted by itself within 26 s of the kernel's start. So both places on the card have now been written and started.
- `/sd`: the same 417 files, sizes and times. First picture 5.6 s on the kernel clock. No read or write errors in the kernel log.
- `lx-update check` afterwards: nothing newer.

## Wi-Fi and the Store over it

2026-12-27, version 2026.12.27-1000:

- The owner joined a WPA2 network (2.4 GHz) from the settings, the password typed on the TV. Connected 2 s after the password was confirmed, address 6 s later. Signal -62 dBm, 286 Mbit/s.
- With the cable in, the cable is used (Wi-Fi has metric 100). Its way to the internet taken out by hand: the list of the Store was there after 1 s; Calculator removed and
  installed again with the Store's own buttons, 198 kB over `wlan0`, checksum that of the release, and it starts.
- By reading the settings: `ignore_routes_with_linkdown` was 0, so with only the cable pulled out the board would have gone on using it. Set by `sbc-ethernet` from the next system on; `tests/two_networks.sh`.
- Not tried on the board: the cable really pulled out, 5 GHz, Wi-Fi joining by itself after a restart.

## Clocks while Dreamcast runs

2026-12-27, version 2026.12.27-1000. CPU 408 to 2016 MHz (`ondemand`), GPU 300 to 800 MHz (`simple_ondemand`), memory always 1056 MHz. At the home screen 816 and 300 MHz.
The home screen's number is the clock at that moment. Changed every 10 s within one run, `reicast_threaded_audio=disabled`:

| Scene | Clocks as they are | CPU held at 2016 MHz (and GPU at 800) |
|---|---|---|
| Crazy Taxi 2, city | CPU 2001 to 2016, GPU 787 to 800: 83, 83, 81, 86 % | 81, 83, 78 % |
| Sega Rally 2, title and demo | CPU 2016, GPU 717 to 800: 51, 53, 55 % | 51 to 62 %, the scene changes |
| Crazy Taxi 2, menu | CPU 1510 to 1555: 99 pictures/s, not held back | 100 pictures/s |

- So the two slow games already have the full clocks, and holding them there gains nothing measurable. Up to 58 °C, no throttling seen.
- RetroArch-PI's nine Flycast patches and its six options are all in our build. Its own log has Sega Rally 2 at 67 % on the Zero 3 (stopwatch), 77 % with the SH4 at 250 MHz and frame skip 3.
- Not measured: whether held clocks give fewer sound gaps, as RetroArch-PI found with `schedutil` and Mario Kart 64.

## Nintendo 64: white flashes

2026-12-27. The owner saw white pictures between the others in Mario Kart 64, and one crash. My tests before had measured the speed and looked at single screenshots; neither shows this.

- Cause: Rice reports a picture at every change of the N64's display address, also when it has drawn none. In RetroArch the frame keeps what was in it; ours was the display's, another one after each
  picture, with anything in it. Now the host keeps the picture and copies it (`keep` in `sdk/libretro/emus.py`).
- Counted on the board, 38 s of Mario Kart 64 with the same presses: 433 flashes before, 0 after. Seven games: 0. Speed the same (100 %).
- Dreamcast and PSP, 8 games: they draw every picture they report; no fault. (Gunbird 2's logo pulses by itself.)
- `play <seconds> look=1` counts flashes in any emulator that uses the GPU; `tests/emulators.py --part testgl` does it on the PC, and fails without the fix.
- **The crash is not explained.** No crash report of that day on the card, and the launcher's log has one N64 session, ended without an error. 32 starts of the seven games in 5 minutes, with the
  HOME menu and forced stops: none crashed.

### Speed after the fix

2026-12-27, 45 s a game, START and A pressed, 5 s at a time; the first 5 s are loading.

- 100 % most of the time in all seven. Dips of 5 s: Mario Kart 64 91 %, Super Mario 64 94 %, Zelda 82 %, Star Fox 64 96 %, Yoshi's Story 73 % (one stop of 0.9 s).
- Wave Race 64 is the slowest: 94, 91 and 96 % for 15 s in a row with 162 sound gaps, then 100 % again. With the processor held at 2016 MHz: 99, 97 and 101 %, 48 gaps. One run each.
- "Pictures a second" are the ones the core reports, not how many the game draws; many N64 games draw 20 or 30.

## Clock levels and the speed display

2026-12-27. An app says how fast the processor is at least while it runs (`papp_module_t.clock`: auto, steady, full); N64 says full. Wave Race 64, 58 s, same presses, two runs each, in turn, without the first 5 s:

| | Speed on average | Sound gaps | Processor's least |
|---|---|---|---|
| auto | 97.6 and 97.9 % | 154 and 153 | 408 MHz |
| full | 99.3 and 99.4 % | 50 and 42 | 2016 MHz |
| full, with the speed display | 99.2 and 99.4 % | 51 and 44 | 2016 MHz |

- 49 to 53 °C at the end of the runs. In the HOME menu and after the game the least is 408 MHz again.
- The speed display uses the menu's plane, which then reads 432x36 pixels, not the whole screen; its changes come with a picture of the app.
- Its FPS are the pictures an app gives to the screen. An N64 game that draws 20 or 30 is still counted as 60: the emulator gives each picture again.
- `steady` (1200 MHz) is not measured with a real app, and none uses it yet.

## Game menu in the HOME menu

2026-12-27, new lx-core and lx-run started from memory. HOME, Game menu opened the emulator's own menu, and the game went on after it, with a game in each of:
a26 a78 a800 arcade dc fba gb gba gbc genesis gg n64 neogeo nes pce psp psx sgx sms snes spectrum. Doom: its own menu. The board suite: 105 checks, none failed.

- Not tried, no game for them here: col, gw, lynx, ngp. They are built and on the card.
- **Advance Wars 2 crashes GBA** at the first picture, also with the emulator from before this change: the game file is damaged, not the emulator. The game's code (0803ca94) takes addresses
  from a table at 08522038; the file has rubbish there, and no such table anywhere else, so it jumps to a845cd38. With `gpsp_drc=disabled` (interpreter) the same file "runs" at 100 % with a white screen only:
  a picture count alone does not show that a game works. MD5 of the file: 854f09b208feba40e7664e2fd9395c70. The other five GBA games run.
- The same evening system 2026.12.27-1423 was installed with `lx-update install --unsigned` into b; it started at once and was made the good one within 28 s of the start. `/sd` and `/data` as before.

## The games of the P4 and of the e3d engine

2026-12-27, system 1423. Each started from memory, with pad presses, its pictures looked at. Pictures a second after the start, memory in use:

| Games | | |
|---|---|---|
| carrotpeak cinderhorn driftrock dustline gorgewing shardwall skyguard skyrift spacekarting voidmarch whackamole | 60 | 33 to 44 MB |
| Quake | 60 | 11 MB |
| Duke Nukem 3D | 60 | 3 MB |
| OpenTyrian | 60 | 2 MB |
| Descent | 60 in the level, 35 in the briefing | 5 MB |

- Quake and Duke crashed at first: half of an address was lost. A library linked for 0x10000000 is loaded there by glibc (code at 0x10010000), and memory from 0x20000000 on was free.
- Duke saved a game; Quake saved one and loaded it. Saving in OpenTyrian and Descent was not tried; Descent saves with Alt+F2, so only with a keyboard. Sound was not listened to.
- Quake passes over the first A in its menu after "New game", on the P4 too by its source.
- Runs of 12 to 35 seconds, with no person playing.
- Descent II with the free demo's three files: 60 in the level, 45 to 57 in the briefing; START opens its game menu, and so does "Game menu" in the HOME menu; it saved a game and
  listed it for loading. The full game was not tried. A `descent2.hog` without its `descent2.ham` next to the demo stops the demo ("Not enough strings"): the game opens it first.

2026-12-27, the Store with these 15 games is public (list 1798378204). The board's own `lx-store`, started outside of the launcher with a folder in memory
as its card, read the list and installed all 19 apps: each file is the signed one, each has its icon. Not looked at: the Store's screen with 19 apps.
On an empty card the 11 e3d games come on the main page, not into Games: `lx-store` goes by the app's id (`game.`), as the P4 does, and theirs start with the author.

## Space Karting HD: what a picture costs the GPU

2026-12-27, system 1423, 640x480, the GPU at 800 MHz throughout (145 looks in 29 s). From `spacekarting_hd parts`, the scene drawn twice a picture so that the display does not hide it:

| Change | ms a picture |
|---|---|
| As first written: 4 samples on the display, relief everywhere, 54,000 triangles | 24 |
| 4 samples in a texture instead (`EXT_multisampled_render_to_texture`) | 22.6 |
| Light worked out at the corners instead of at each point | 18.9 |
| Relief only within 96 m, fewer far triangles | 16.8 |
| Fog at the corners, 16-bit ground textures | about the same |
| `glDiscardFramebufferEXT` on the depth buffer | 14.8 |

- lima 26.2.8 writes the depth buffer to memory at the end of every picture in a framebuffer of the app's own (`lima_job.c`), unless it is discarded.
- The processor's time does not add to the GPU's: 5 ms more of it changed nothing.
- `LIMA_DEBUG=shaderdb` with `MESA_SHADER_CACHE_DISABLE=true`, set by the program before it opens the GPU, prints each shader's length.
- Two races of 50 s with sound, the computer driving: REDROCK RUN 2970 pictures, 42 late; NEON RIFT 2950, 65 late, the worst two seconds at 53. In each, 23 of the late ones are in the first two seconds.
- Title, menu, pause and "Game menu" of the HOME menu tried with pad presses. Not yet played by a person; the sound was not listened to.

## Dustline HD: pictures a second

2026-12-27, system 1423, 640x480, the computer driving, the race's first 33 s without its first 4 s, looks of 2 s, `clock="steady"`:

| Stage | Average | Slowest 2 s |
|---|---|---|
| Pine Valley | 58.7 | 55.5 |
| the snow stage | 58.1 | 52.5 |
| Sun Mesa | 59.7 | 57.5 |

What the parts of a picture cost, from `dustline_hd parts` standing still in Pine Valley (40 ms with nothing left out; drawing and showing one after the other, so more than in play): plants 15 ms, car and other models 4 ms, of the plants those beyond 140 m 6 ms and the grass 3 ms. On the snow stage: land 7 ms, plants 6 to 9 ms, road 4 ms, car and models 4 ms, dust and shadow 2 ms.

## Nothing drawn late: what it costs

2026-12-27, system 2030, as above, before -> after the pieces pass into each other and the view reaches farther:

| | Average | Slowest 2 s |
|---|---|---|
| Space Karting HD, track 0 | 59.8 -> 58.6 | 58.0 -> 53.0 |
| Space Karting HD, track 1 | 59.1 -> 58.4 | 54.5 -> 51.5 |
| Dustline HD, Pine Valley | 57.2 -> 56.2 | 54.0 -> 52.5 |
| Dustline HD, Frost Pass | 56.7 -> 55.6 | 51.0 -> 49.5 |
| Dustline HD, Sun Mesa | 59.3 -> 59.0 | 55.0 -> 52.0 |
| Gorgewing HD, 64 s, the computer flying | 59.4 | 54.0 |

Filtering along the slope (`GL_EXT_texture_filter_anisotropic`) works on lima: 4x on a road 0.5 ms a picture, 2x on canyon walls 1.7 ms.

## Bluetooth controllers

2026-12-27, system 1423. The adapter was on and found devices, but no controller, keyboard or mouse could have been used: Buildroot builds BlueZ without `hid` and `hog`
unless asked (`BR2_PACKAGE_BLUEZ5_UTILS_PLUGINS_HID`). `bluetoothd` had neither `input-hid` (classic) nor `input-hog` (low energy) in it.

With both, the new `bluetoothd` run from the board's memory: it starts, powers the adapter, 9 devices heard in 10 s (none a controller). A pad made through `/dev/uhid` on the
Bluetooth bus, as BlueZ makes one, reached lx-core as a pad. Not tried: a real one. `hid-microsoft` and `hid-apple` are built into the kernel now, since nothing here loads a module when a device connects.
`check-image.sh` looks for all this.

The same evening system 2026.12.27-2030 was installed with `lx-update install --unsigned` into a: made the good one within 29 s of the start, first picture of lx-core at 5.62 s on the kernel clock.
The owner had paired an 8BitDo Ultimate 2C Wireless (2dc8:301b, low energy). After the restart it connected by itself: input device at 9.3 s, player 1 in lx-core, driver `hid-generic`.

**First start on a new card.** 2026-12-28, image 2026.12.28-1900 on a spare 32 GB card: the partition was made and the setup opened by itself. The same pad paired, its input device came, and the
setup went on in that moment, which cancelled the pairing (`AuthenticationCanceled`): it did so once the search had lasted over 60 s. Twice in vain, the third try was quick enough. Now it waits for
the end of the pairing; `ui_setup.py --part setup3` has a pad that comes after a minute. Over Bluetooth this pad has 16 buttons in Android's order (A B C X Y Z L1 R1 L2 R2 SELECT START HOME L3 R3), as the
owner's answers to the button questions showed: it has a line in `core/gamepads.txt`. Its right stick's button (number 15) is beyond the 14 the launcher counts.

The same evening image 2026.12.28-2017 on the same spare card: files on `/sd` kept, the pad paired on the first try, 15 s after the search began (so the case of over 60 s was not tried on the board). Then
system 2026.12.28-2017 with `lx-update install --unsigned` into a of the main card: made the good one within 28 s of the start, first picture at 5.60 s on the kernel clock, apps, games and settings as before,
no setup.

**A controller that was paired elsewhere.** 2026-12-28, main card: the pad had been paired with the spare card's system since, and did not come back here. In pairing mode the 8BitDo takes a new Bluetooth address
each time (the last number goes up), so it shows as a new device beside the old one. With the new lx-core run from memory: 10 s without a controller, then the search; found, paired and back on the home screen
within about 3 s. The old entry stays in the list.

**Sticks that keep going.** 2026-12-27, the same pad, system 2030. It sends 137 reports a second. From the radio to the input device they took 11.65 ms in the middle and up to 89 ms; the system wrote 210 times
a second to the card, 550 MB in 50 minutes, and the log filled. With `/var/lib/bluetooth` in memory: 0.4 to 0.6 ms, at most 2.4 ms, no writes. Cause: kernel 6.1.118 tells
bluetoothd "connected" with every packet, and it stores "last used" each time. `os/patches/linux/0001-bluetooth-say-connected-once.patch`; `check-image.sh` looks for it.

2026-12-28, system 2026.12.28-0146, installed with `lx-update install --unsigned` into b: made the good one within 25 s of the start, first picture of lx-core at 5.60 s on the kernel clock.
The same pad connected by itself. 4111 reports in 30 s: 0.14 ms in the middle, at most 0.4 ms, no card writes in that time. `/var/lib/bluetooth` is on the card as before.

## ESP-NOW with the board's own Wi-Fi
2026-12-29, spike S6 (`spikes/s6_espnow/`), the P4 with launcher 0.54.0 beside it, channel 1, 8BitDo connected over Bluetooth. Changed modules in memory
only. Round trips measured on the side that asks:

| | 32 bytes | 250 bytes | 1470 bytes |
|---|---|---|---|
| ROCK 2F asks, not joined | 200 of 200, 5.2 ms | 200 of 200, 4.5 ms | 200 of 200, 10.1 ms |
| ROCK 2F asks, joined to Wi-Fi on channel 1 | 200 of 200, 5.4 ms | | 200 of 200, 10.4 ms |
| P4 asks, not joined | 200 of 200, 6.0 ms | | |
| P4 asks, joined | 200 of 200, 8.3 ms, most 133 ms | | |

- P4 sending as fast as it can, 32 bytes: 618 packets/s, no gap over 15 ms. Packets to all, one a second, joined: 14 heard in 15 s.
  The P4 hears ours to all.
- With the driver as it is: no packet to all arrives, and we hear nothing for 32 of every 85 ms (47 gaps in 4 s), so the P4 lost 37 of 100. Not
  the cause: length of the stays, power saving, Bluetooth driver unloaded, `bt_on` = 0. The cause is `enable_nullcts` = 1.
- Joined, 10 pings to the router: none lost, 18 ms on average, 120 ms at most.
- Not tried: a Wi-Fi network on another 2.4 GHz channel (5 GHz: see below), how the controller feels meanwhile, long runs, encrypted peers, two ROCK 2F,
  speed at which we send. The driver measured also had a try at the monitor mode fault, taken out afterwards.
- Monitor mode crashes the driver.

**As built for apps** (2026-12-29, `docs/ESPNOW.md`): the image's modules, launcher and `lx-espnow` in memory, the P4's own test app on both sides, the P4 joined to a Wi-Fi network too.

| | |
|---|---|
| ROCK 2F asks, joined, 200 x 32 / 1470 bytes | none lost, 12 / 19 ms. The trial program took 9.3 ms (32 bytes) in the same minute: the radio was busier than in the table above |
| ROCK 2F asks, not joined, 200 x 32 bytes | none lost, 11 ms |
| 1500 x 250 bytes, joined | 4 lost, 12 ms, most 72 ms |
| P4 asks, 200 x 32 bytes | all 200 answered |
| We send as fast as we can, 32 / 1470 bytes | 1542 / 177 packets a second, all acknowledged |
| P4 sends as fast as it can, 32 bytes | 1934 packets in 4 s |

- Off the network for the app (`set_only`) and back: joined again after 1.9 s. An app that is stopped by force: `lx-espnow` ends, the driver's setting is back at N.
- Starting while the Wi-Fi looks for its network took 0.2 to 1.6 s; `lx-espnow` waits up to 8 s for the radio.
- Afterwards 10 pings to the router: none lost.
- System 2026.12.29-2058 installed the same evening, 5 GHz network (channel 36), ESP-NOW on channel 1: 3 % lost (7 of 200, 9 of 300 at 32 bytes; 5 of 100 at 1470 bytes),
  11 / 20 ms. Wi-Fi goes on beside it but slowly: 20 pings to the router, none lost, 181 ms on average instead of 3; normal again right after.

### Space Karting HD against a P4

2026-12-29, system 2058, game 1.1.0 run from memory; the P4 (launcher 0.54.0) with Space Karting 1.0.2 as released. One lap, the computer flying both players' karts, channel 1.

| Host | The guest's own kart moved by corrections | Others' karts | The host's worlds used |
|---|---|---|---|
| P4 | at most 0.04 m | 0.00 to 0.02 m on average, at most 1.3 m | all of 755 |
| ROCK 2F, two races | at most 0.43 m | 0.00 to 0.05 m on average, at most 4.7 m, once | 839 of 859, 726 of 753 |

- 60 pictures/s for most of the race on the ROCK 2F, 50 to 56 in single stretches of 2 s; as host 59.4 on average.
- Looking for a race on all channels, a new one every half second, costs no pictures.
- Open: the Wi-Fi chip's own address looks like one that was never set. If another ROCK 2F has the same, the two do not hear each other: `lx-espnow` drops what comes from its own address. Compare
  `/sys/class/net/wlan0/address` as soon as there is a second board.

## Wheels with force

2026-12-28, system 2030, a Logitech G25 made through uinput (`vpad wheel`), as the kernel's `hid-lg4ff` would show it: steering, pedals and paddle arrive, the spring of the user holds outside
apps and comes back after them, a steady push and a shake on top of it reach the motor. Not tried: a real wheel, and with it the change from its start-up mode to the native one, which the kernel driver does.
That driver is in system 2026.12.28 and later; `check-image.sh` looks for it. With system 2030 a G25 has no force.

A joystick or wheel without a driver's name (uinput) lost its counted buttons: it was taken for a gamepad whose driver names them. Fixed in `core/pad.c`, test in `pad_test.c`.

## System 2026.12.30-1748, 2026-12-30

- Before (2026.12.29-2058): Wi-Fi had its address first (17.8 s, cable 24.3 s), `/run/resolv.conf` was `rw-------`, the Store failed three times with "Error (0)":
  the fault of `docs/A733.md`, "Apps and the Store found no address".
- After: the cable was first at the restart, so Wi-Fi first was made by hand: list `rw-r--r--`, and names, TLS and HTTP work in the app `net_test`.
- The USB network adapter is at 480 Mbit/s here by itself (it is on `2-1.2`), as is the radio (`2-1.4`): `ETHERNET_USB2` is not needed.
- Installed over the network, back after 17 s, confirmed as good after its restart.

## Bluetooth slows Wi-Fi on 2.4 GHz, 2026-12-30

- The owner's SpeedTest ran once over Wi-Fi alone, then "could not find servers". Minutes later the same request worked 12 of 12 times in the app and 10 of 10 in a probe.
  A real test brought a bad link back: rate from 68 to 1 Mbit/s within 3 s and 1 to 2 for the next 18 s, pings lost, signal unchanged (-65 dBm).
- Downloads of 7 s, 2.4 GHz channel 1, Bluetooth switched on and off in turn, no pad connected (so the launcher was looking for one):
  on 348, 500, 560 KB/s; off 1479, 1287, 1103. With the pad connected, one run of 13 s: 331. A PC on the same Wi-Fi: 4500.
- Both share the AIC8800's one 2.4 GHz radio. Not known: how much is the search for a pad and how much a connected pad; whether the failed server search
  was this (likely, not seen happening); the Zero 3W, which has the same chip.
- A connected pad is worse than the search (the launcher searches only while there is no pad). The 8BitDo is an LE link, every 11.25 ms, 137 reports/s.
  Downloads of 6 s: 722 KB/s every 11.25 ms, 736 every 15 ms, then the link collapsed during 30 ms (rate 137 to 1 Mbit/s in 2 s) and stayed so for the next six
  downloads, over a minute, at every interval: 0 to 3 KB/s. About 5 s after Bluetooth was switched off it was back (924 KB/s). A second time it collapsed within 3 s.
- Tried without effect once it has collapsed: other intervals (11.25, 15, 30 ms), Wi-Fi power saving off (`wpa_cli set ps 0`).
- The driver's `CONFIG_COEX` is on: it asks the chip to share (`MM_SET_COEX_REQ`: null frames yes, CTS yes, no timer, no time slots). The other values are untried.
- The other values, sent by a test driver over the running system: CTS off, null frames off, both, the timer, `bt_on` 0. None keeps the link up. In 18 clean
  tries of 12 s (three settings in turn) 8 got no address within 25 s and most of the others stalled. Time slots: not tried. The driver stays as it is.
- **5 GHz is the way out, also with a weak signal.** In turns, pad connected all the time (138 reports/s), a fresh connection each time, 12 s:
  2.4 GHz (-63 dBm) 621, 41 (stalled 9 s), no address, 159 KB/s (stalled 6 s); 5 GHz (-83 dBm) 811, 736, 779, 676, about 950 once it ran, no stall after the first
  2 s. Bluetooth off or on makes no difference there: 716, 1040, 1029, 1013 against 953, 1031, 995, 1037.
- wpa_supplicant takes the stronger signal, so mostly 2.4 GHz. `sbc-wifi-band` now goes to 5 GHz when the same network is there with -86 dBm or more. Tried with the
  pad connected: 3 of 3, 11 to 21 s after it had joined on 2.4 GHz. Where there is only 2.4 GHz nothing is better than before.
- After a failed try `udhcpc` waited 20 s before it asked for an address again: now 3 s (`-A 3`).
- For whoever measures: `lx-bt` switches Bluetooth on again when it starts, so "off" needs a stopped `bluetoothd`; `reassociate` returns before the link is gone.
- The owner's SpeedTest over 5 GHz alone (-84 dBm), pad in use, three runs, all finished: 4.0, 2.2, 3.0 Mbit/s down, 8.8, 8.4, 9.1 up.
- System 2026.12.30-1957 with this installed: back after 16 s, confirmed as good, on 5180 MHz, names, TLS and HTTP work in the app, pad and games there.
- Open: at that start Wi-Fi had joined after 13.4 s, but its address came after 49.6 s: about ten requests without an answer, on 5 GHz. Seen once on this system.
  Between two joins of the same day it mostly took 0 to 2 s.
- The rule since then: `bluetooth_stops_24ghz = true` in `boards/rock2f.toml` lets `sbc-wifi-band` take 5 GHz down to -86 dBm, and the launcher says on the Wi-Fi
  screen, and once per start for 12 s on the home screen, that a Bluetooth pad and 2.4 GHz do not go together. Not when there is a cable. `tests/ui_radio.py`.

## The true clock (2026-12-31)

Under load `scaling_cur_freq` and `cpuinfo_cur_freq` say 2016000; the cores do 1756 to 1778 MHz, counted by `apps/boardbench/` in three runs (`docs/BENCHMARKS.md`). MHz in the speed display and in older notes are the kernel's.

Why (same day, system 1414): the kernel only asks the firmware for a speed. The clock comes from an oscillator inside the processor (PVTPLL), and its true speed follows the core's voltage. `cpuinfo_cur_freq` is what was asked for.

| Asked, MHz | Voltage, V | True, MHz |
|---|---|---|
| 1008 | 0.873 | 1070 |
| 1200 | 0.873 | 1199 |
| 1416 | 0.937 | 1365 |
| 1608 | 0.987 | 1568 |
| 1800 | 1.024 | 1644 |
| 2016 | 1.065 | 1749 |

At start the kernel tests the chip (`pvtm=1395`: 1395 MHz when asked for 1608 at 0.9 V) and picks voltage grade 3 of 0 to 11 (`pvtm-volt-sel=3`), 1.0625 V for the top step. Others with this chip saw 1610 to 1896 MHz at 2016.
Not tried: the kernel's `rockchip_pvtpll_calibrate_opp` looks for the voltage that gives the asked speed, but needs `rockchip,pvtpll-avg-offset`, `-min-rate` and `-volt-step` in the device tree, which `rk3528.dtsi` lacks. The table's limit is 1.1 V. From 0.9 V -> 1395 and 0.987 V -> 1568 (2 MHz per mV) that would be about 1820 MHz, 4 % more: an estimate.
