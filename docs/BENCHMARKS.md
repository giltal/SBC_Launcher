# What each board can do

One program, `apps/boardbench/`, measures every board in the same way: the same file, started by the launcher as any app. Owner's wish, 2026-12-31.

<!-- results: made by apps/boardbench/compare.py --write -->
| | Orange Pi Zero 3W | Radxa ROCK 2F | Raspberry Pi 4 Model B Rev 1.5 |
|---|---|---|---|
| Cores | 2x A76 + 6x A55 | 4x A53 | 4x A72 |
| Memory, MB for the system | 953 | 1979 | 906 |
| Measured | 2026-12-31, 1.0.0 | 2026-12-31, 1.0.1 | 2026-12-31, 1.0.1 |
| **Points** (Zero 3W = 100) | | | |
| One core | 100 | 30.7 | 40.4 |
| All cores | 100 | 35.7 | 47.9 |
| Memory | 100 | 37.3 | 38.7 |
| GPU | 100 | 80.2 | 222 |
| **Processor** | | | |
| Clock of a fast core, measured, MHz | 1,999 | 1,747 | 1,750 |
| Clock of a small core, MHz | 1,768 | - | - |
| CoreMark, one fast core | 14,949 | 5,853 | 9,162 |
| CoreMark, one small core | 6,824 | - | - |
| CoreMark, all cores | 52,888 | 22,364 | 36,232 |
| Interpreter with jumps nobody can guess, one fast core, M instructions/s | 264 | 66.1 | 60.3 |
| n-body, one fast core, M steps/s | 7.93 | 1.64 | 3.42 |
| n-body, all cores | 18.7 | 6.38 | 13.1 |
| Vector unit, one fast core, GFLOPS | 31.7 | 13.8 | 14.0 |
| Vector unit, all cores | 140 | 54.9 | 56.9 |
| **Memory** | | | |
| Read, one fast core, GB/s | 11.8 | 2.28 | 3.96 |
| Write | 7.54 | 5.99 | 2.96 |
| Copy | 4.95 | 1.19 | 2.25 |
| Copy, all cores | 4.47 | 2.34 | 1.67 |
| One access within 16 KB, ns | 2.02 | 1.77 | 2.32 |
| within 256 KB | 7.72 | 30.5 | 14.0 |
| within 1 MB | 29.2 | 152 | 62.0 |
| within 64 MB | 146 | 195 | 161 |
| **GPU** | | | |
| Colour, blended, Mpixel/s | 395 | 694 | 1,770 |
| Texture, blended, Mpixel/s | 271 | 613 | 900 |
| Long shader, Mpixel/s | 38.0 | 26.0 | 90.1 |
| Triangles, million/s | 23.8 | 8.15 | 35.4 |
| Draw calls, thousand/s | 135 | 227 | 464 |
| New pictures from memory, MB/s | 205 | 132 | 248 |
| A game's scene at 640x480, frames/s | 175 | 81.6 | 328 |
| at 1280x720 | 107 | 39.0 | 153 |
| at 1920x1080 | 66.1 | 19.3 | 80.3 |
| **Memory card** (the card's speed too) | | | |
| Write, MB/s | 20.2 | 10.6 | 12.2 |
| Read, MB/s | 23.9 | 67.7 | 44.2 |
| 4 KB reads a second | 2,020 | 2,951 | 1,758 |
| **All cores and the GPU busy for three minutes** | | | |
| Processor keeps, % | 88.2 | 99.6 | 100 |
| GPU keeps, % | 99.6 | 99.7 | 99.6 |
| Hottest, C | 86.3 | 63.3 | 78.9 |
| At the start, C | 65.0 | 40.7 | 64.8 |
<!-- end of results -->

**These are results of version 1, and its interpreter test was not what it was called.** It jumped in an order no core can guess, which no real program does, and that made the A72 look no better than an A53 (found on
2027-01-01, after the owner doubted the numbers). It is now "jumps nobody can guess". Version 2 (`version.txt` 2.0.0) has a program with loops as the interpreter, and its points do not count the jumps. The points above still do.
Version 2 is measured on the Pi 4 and the Pi 5 so far (`apps/boardbench/results/v2/`), below. The other two boards have to be measured again before they can stand side by side.

## Raspberry Pi 5 beside the Pi 4, version 2

Both 1 GB, 2027-01-01. Pi 5: system 2027.01.01-1027, no fan found by the firmware.

| | Pi 5 | Pi 4 | |
|---|---|---|---|
| Clock, measured, MHz | 2,387 | 1,771 | 1.3 |
| CoreMark, one core | 17,970 | 9,281 | 1.9 |
| CoreMark, all cores | 71,010 | 36,700 | 1.9 |
| Interpreter, one core, M instructions/s | 357 | 124 | 2.9 |
| Interpreter, all cores | 1,409 | 497 | 2.8 |
| n-body, one core, M steps/s | 9.39 | 3.45 | 2.7 |
| Vector unit, one core, GFLOPS | 38.0 | 14.1 | 2.7 |
| Memory, points | 66.6 | 34.9 | 1.9 |
| GPU, points | 568 | 222 | 2.6 |
| A game's scene at 1920x1080, frames/s | 227 | 80.3 (version 1, the same test) | 2.8 |
| glmark2 at 800x600 | 1,786 | 897 | 2.0 |
| Processor kept after three minutes of everything, % | 83 | 100 | |
| Hottest, C | 85 | 77 | |

- **Heat**: from 40 s on, at 82 C, the chip slows itself down. At the end it ran about 1.97 GHz. That is without a fan, with all cores and the GPU busy: no game here does that. After the emulator and game tests it had 53 to 56 C.
- "Jumps nobody can guess" are as fast as the loops here (356): this core learns the 1024 instructions by heart. The test says nothing about a core this good.
- Copying with all cores is slower than with one (1.7 and 3.3 GB/s), as on the Pi 4. One run only.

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
- **Heat, no fan**: 63 C after three minutes with everything busy, and no slower. It stays much cooler than the Zero 3W (86 C, 88 %).
- **How exact**: two runs differ by 1 to 2 %, but triangles are 8.2 or 9.5 million from run to run (four runs, twice each), all cores writing by 7 %, the memory card by up to 37 %.

## What it says about the Raspberry Pi 4

Measured 2026-12-31 on a board with 1 GB (Rev 1.5), system 2026.12.31-1425 with the launcher of 2248. Whether the board has a heat sink was not noted.

- **The strongest GPU of the three**: 2.2 times the Zero 3W's points. The scene runs at 328 frames/s at 640x480 and still 80 at 1920x1080; it is first in every GPU test. The four HD games run at 60.0 at 1024x768.
- **One core against the ROCK 2F's A53**, both near 1.75 GHz: 1.6 times in CoreMark, 2.1 in double precision. Jumps that nobody can guess are as slow as on the A53: the A72 guesses 0.92 of them wrong, by its own
  counters, and pays 29 cycles for each instruction. With loops it is 15 cycles and twice as fast. Against the Zero 3W's fast core it has 61 % in CoreMark and 43 % in double precision.
- **Clock**: 1799 MHz on a free core, as the kernel says; the first core loses 1 to 3 % of its time to interrupts. The firmware reports no low voltage and no limit by heat. Code tuned for the A72 is not faster (3 to 7 % slower in the interpreter).
- **Memory** is as slow as the ROCK 2F's by points (39 and 37), and all four cores together read no more than one alone. The second cache reaches 1 MB, four times the ROCK 2F's.
- **Heat**: 79 C after three minutes with everything busy, and no slower.
- **How exact**: one full run only. Its heat test was run twice: 99.9 and 100 % kept, 76 and 79 C.

## What the numbers mean

| Number | What is measured | What it is good for |
|---|---|---|
| Clock | additions that wait for each other: one each cycle. Not what the kernel says, but what the core does | shows a board that promises more than it runs |
| CoreMark | EEMBC's program, unchanged, 10 s or more, its own check passed | comparing with boards elsewhere |
| Interpreter | a made-up processor of 16 instructions with a jump for each, 4 KB of memory, running loops of 8 to 20 instructions; since version 2 | emulators without a recompiler |
| Jumps nobody can guess | the same processor with 1024 instructions in random order | the worst case for a core: its guesses are wrong nearly every time |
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

## glmark2, to compare with others

Our GPU test is our own, so nobody else has numbers for it. `apps/boardbench/glmark2.sh` builds glmark2 2023.01 so that it draws at any size without the display. Results: `apps/boardbench/results/glmark2/`.

| Score, more is better | 800x600 | 1920x1080 |
|---|---|---|
| Raspberry Pi 4, Mesa 26.2.8, 2027-01-01, 3 s a scene | 897 | 295 |
| Raspberry Pi 5, the same Mesa, day and length | 1786 | 497 |
| RK3528 (the ROCK 2F's chip), published, Mesa 25.0.4, GPU clock not stated | 399 | - |
| ROCK 2F, Zero 3W | not measured yet | not measured yet |

The published one: https://www.mail-archive.com/dri-devel@lists.freedesktop.org/msg545769.html. The 63 in `docs/FACTS_ROCK2F.md` came from the "drm" variant off-screen, which is slower by itself: do not put it beside these.
