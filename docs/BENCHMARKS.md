# What each board can do

One program, `apps/boardbench/`, measures every board in the same way: the same file, started by the launcher as any app. Owner's wish, 2026-12-31.

<!-- results: made by apps/boardbench/compare.py --write -->
| | Orange Pi Zero 3W | Radxa ROCK 2F |
|---|---|---|
| Cores | 2x A76 + 6x A55 | 4x A53 |
| Memory, MB for the system | 953 | 1979 |
| Measured | 2026-12-31, 1.0.0 | 2026-12-31, 1.0.1 |
| **Points** (Zero 3W = 100) | | |
| One core | 100 | 30.7 |
| All cores | 100 | 35.7 |
| Memory | 100 | 37.3 |
| GPU | 100 | 80.2 |
| **Processor** | | |
| Clock of a fast core, measured, MHz | 1,999 | 1,747 |
| Clock of a small core, MHz | 1,768 | - |
| CoreMark, one fast core | 14,949 | 5,853 |
| CoreMark, one small core | 6,824 | - |
| CoreMark, all cores | 52,888 | 22,364 |
| Interpreter, one fast core, M instructions/s | 264 | 66.1 |
| Interpreter, one small core | 72.4 | - |
| Interpreter, all cores | 911 | 262 |
| n-body, one fast core, M steps/s | 7.93 | 1.64 |
| n-body, all cores | 18.7 | 6.38 |
| Vector unit, one fast core, GFLOPS | 31.7 | 13.8 |
| Vector unit, all cores | 140 | 54.9 |
| **Memory** | | |
| Read, one fast core, GB/s | 11.8 | 2.28 |
| Write | 7.54 | 5.99 |
| Copy | 4.95 | 1.19 |
| Copy, all cores | 4.47 | 2.34 |
| One access within 16 KB, ns | 2.02 | 1.77 |
| within 256 KB | 7.72 | 30.5 |
| within 1 MB | 29.2 | 152 |
| within 64 MB | 146 | 195 |
| **GPU** | | |
| Colour, blended, Mpixel/s | 395 | 694 |
| Texture, blended, Mpixel/s | 271 | 613 |
| Long shader, Mpixel/s | 38.0 | 26.0 |
| Triangles, million/s | 23.8 | 8.15 |
| Draw calls, thousand/s | 135 | 227 |
| New pictures from memory, MB/s | 205 | 132 |
| A game's scene at 640x480, frames/s | 175 | 81.6 |
| at 1280x720 | 107 | 39.0 |
| at 1920x1080 | 66.1 | 19.3 |
| **Memory card** (the card's speed too) | | |
| Write, MB/s | 20.2 | 10.6 |
| Read, MB/s | 23.9 | 67.7 |
| 4 KB reads a second | 2,020 | 2,951 |
| **All cores and the GPU busy for three minutes** | | |
| Processor keeps, % | 88.2 | 99.6 |
| GPU keeps, % | 99.6 | 99.7 |
| Hottest, C | 86.3 | 63.3 |
| At the start, C | 65.0 | 40.7 |
<!-- end of results -->

## What it says about the Zero 3W

- **A fast core is worth 2.2 small ones in CoreMark, 3.6 in the interpreter and 4.3 in double precision.** An emulator belongs on a fast core. One fast core runs at 1999 MHz, a small one at 1768: what the kernel says is true.
- **The caches**: up to 64 KB an access takes 2 ns, up to 256 KB about 8 (fast core), up to 1 MB about 30, beyond that 110 to 146. Data that fits into 256 KB is about 20 times faster to reach than main memory.
- **Memory is the limit for many cores**: all eight together copy no more than one fast core alone (4.5 and 5.0 GB/s).
- **GPU** (600 MHz): the scene runs at 107 frames/s at 1280x720 and 66 at 1920x1080. Plain colour gives 395 million points a second, 7 layers over 1280x720 at 60 Hz. Long shaders are its weak side: 38 million points,
  less than one layer at that size and rate.
- **Heat, no fan**: with everything busy for three minutes the chip went from 67 to 86 C, the processor kept 88 % of its speed, the GPU all of it. A game uses less than that.
- **How exact**: two runs differ by 1 % for one core, memory and the GPU, and by up to 5 % with all cores (the second began 4 C warmer). An access at a cache's edge (128 and 256 KB, 1 MB) can take 1.7 times as long in another
  run: it depends on which pages of memory the app gets. The card's writing differs by 11 %.

## What it says about the ROCK 2F

Measured 2026-12-31 on a board with 2 GB, system 2026.12.31-1414.

- **Its cores do not run as fast as they say.** The kernel says 2016 MHz under load, `cpuinfo_cur_freq` too; counted additions give 1756 to 1778 MHz, 12 % less, and CoreMark, the vector unit and the
  first cache's 3 cycles fit that number. The true speed follows the voltage this chip gets (`docs/FACTS_ROCK2F.md`), so another ROCK 2F may differ.
- **One core is about as fast as a small core of the Zero 3W**: a quarter of the Zero 3W's fast core in the interpreter. That is what decides about emulators.
- **Memory**: one core reads 2.4 GB/s and copies 1.2, a fifth and a quarter of the Zero 3W. Its caches end at 256 KB; then an access takes 143 ns at once.
- **GPU**: it fills 1.8 to 2.3 times as many points as the Zero 3W's, with simple shaders. Triangles and long shaders are its weak side, so the scene, which has 92,000 triangles, runs at less than half
  the Zero 3W's rate: 80 frames/s at 640x480, 39 at 1280x720. Large plain layers are cheap here, fine shapes are not. Draw calls: 227,000 a second, more than the Zero 3W; with system 1957 it was 55,000. The difference is our change to the graphics driver (`os/patches/mesa3d/`), which 1414 has and 1957 had not; a scene with few calls gains nothing from it.
- **Heat, no fan**: 62 C after three minutes with everything busy, and no slower. It stays much cooler than the Zero 3W (86 C, 88 %).
- **How exact**: two runs differ by 1 to 2 %, but triangles are 8.2 or 9.5 million from run to run (four runs, twice each), all cores writing by 7 %, the memory card by up to 37 %.

The Raspberry Pi 4 is not measured yet.

## What the numbers mean

| Number | What is measured | What it is good for |
|---|---|---|
| Clock | additions that wait for each other: one each cycle. Not what the kernel says, but what the core does | shows a board that promises more than it runs |
| CoreMark | EEMBC's program, unchanged, 10 s or more, its own check passed | comparing with boards elsewhere |
| Interpreter | a made-up processor of 16 instructions with a jump for each, 4 KB of memory | emulators without a recompiler |
| n-body | five planets, double precision, plain C | physics |
| Vector unit | independent multiply-adds of 4 numbers: the most the core can do | sound, pictures, codecs |
| Read, write, copy | 64 MB, in order; with all cores each has a part of its own | large pictures and levels |
| One access | a way through all lines of a buffer in random order; includes looking up the address | where the caches end: the steps in the curve |
| Colour, texture, long shader | layers over a picture of 1280x720, each mixed with the one below, so that none can be left out. The shader has 24 multiply-adds of 4 numbers for each point | how many points a frame has room for |
| Triangles | a grid of 32,258 small ones | |
| Draw calls | small squares, each with a new setting: work for the processor and the driver | many different things on the screen |
| New pictures | 640x480, 16 bits, given to the GPU and drawn | emulators, films |
| A game's scene | 60 rings with texture, light and fog, 92,162 triangles, 61 draw calls | what to expect of a 3D game |
| Heat | the interpreter on all cores and the scene at once: the last half minute compared with the first | whether it stays fast without a fan |

- **Points**: each number divided by the Zero 3W's, then the geometric mean, times 100. `apps/boardbench/ref.h` holds the Zero 3W's numbers and is never changed.
- All GPU tests draw into a picture that is not shown: the TV's 60 Hz do not count. The GPU must be done before the clock stops.
- CoreMark gives each core the same amount of work. With two kinds of cores the fast ones wait at the end, so its number for all cores is lower than what the cores can do; the other tests count
  what each core did in the same time.
- Everything is built for the oldest core we have (`-O3 -mcpu=cortex_a53`), as apps from the Store are. The best of two or three times counts, so what runs beside it does little harm.
- A hot board is slower with all cores (the Zero 3W by 10 % right after the heat test). So the app waits until the chip is below 65 C, or does not get cooler any more; `start.temperature` is in the file.
- The app asks for the full clock (`clock="full"`).

## How to measure a board

1. Start Board Benchmark and choose "Measure this board" (about two and a half minutes) or "with heat test" (three more). Press nothing meanwhile. For numbers to publish: nothing else busy, no download, the
   board as it is sold or with the cooler named.
2. Fetch `/sd/data/boardbench/<board>.json` with `papp_dev.py get` into `apps/boardbench/results/`.
3. `python apps/boardbench/compare.py --write` makes the table above. `--same a.json b.json` shows how far two runs are apart.

`tests/bench.py` runs all of it for a moment on a PC and looks at the result file and the five pages.

If a test is changed so that its number changes, the main version goes up: `compare.py` refuses to put different main versions side by side.
