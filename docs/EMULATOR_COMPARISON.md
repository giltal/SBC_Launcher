# Emulators: the P4's against RetroArch-PI's

**Done the same day:** NES, SNES, Genesis, Master System, Game Gear and PC Engine are replaced, with current versions (`docs/EMULATORS.md`). 23 games on the board: all with a
picture, 100 % speed, no sound gaps; processor at 2016 MHz: NES 9-24 %, SNES 23-53 %, Genesis 17-22 %, Master System and Game Gear 7-14 %, PC Engine 14-16 % of one
core. At the automatic clock too, in eight of them: 100 %, Kirby Super Star 99 % in the 5 s looked at. Game Boy, Game Boy Color and Atari 7800 followed: eleven more games, 100 %, 6-12 %. Saved, left and resumed in each. Not played or listened to by a person. What follows is the comparison before that.

2026-12-28, ROCK 2F, system 2026.12.28-0146. The same game files in both, one after another, processor held at 2016 MHz. "CPU" is of one core (there are four).
RetroArch-PI's cores were built for a trial with our libretro host, at the versions it pins; they are not in the launcher. Looked at on screenshots of the first
15 to 20 seconds; nobody played them or listened to them. Every run with a picture or without held 60 a second (Spectrum 50; the P4's Atari 7800 shows 30).

| System | P4's core (in use) | CPU | RetroArch-PI's core | CPU | What the pictures showed | Proposal |
|---|---|---|---|---|---|---|
| SNES | snes9x, cut down | 12-21 % | Snes9x 2005 | 11-33 % | P4: no picture in Yoshi's Island (Super FX 2), Kirby Super Star and Super Mario RPG (SA-1); Star Ocean refused, too large. RetroArch-PI's: all of them | Replace, with full Snes9x (23-57 %) |
| Game Boy Advance | not used here | - | gpSP, ARM64 JIT | 10 % (earlier) | Ours is RetroArch-PI's already, same version | Keep |
| NES | nofrendo | 5-7 % | FCEUmm | 13-15 % | P4: no picture in Castlevania III and Recca. FCEUmm and Nestopia (18-24 %): both | Replace with FCEUmm |
| Genesis | gwenesis | 19-26 % | Genesis Plus GX | 20-49 % | P4: no picture in Virtua Racing (its SVP chip). Sonic 2 and Gunstar Heroes fine in both | Replace |
| Master System | smsplus | 7-8 % | Genesis Plus GX | 8 % | P4: vertical stripes in both games tried | Replace, broken today |
| Game Gear | smsplus | 7 % | Genesis Plus GX | 7 % | P4: vertical stripes | Replace, broken today |
| PC Engine | huexpress | 7-9 % | Beetle PCE Fast | 17-18 % | P4: black in all three games tried. Beetle: fine in both tried | Replace, broken today. Our SuperGrafx app plays `.pce` too |
| Game Boy, Color | gnuboy | 4-5 % | Gambatte | 6-7 % | Same picture in both | Replace later, for accuracy |
| Atari 7800 | ProSystem | 7 % | ProSystem | 10 % | Same core; the P4's shows 30 pictures a second, the other 60 | Replace later |
| Atari 800 | Atari800 | 6 % | Atari800 | 11 % | Same picture in both | Keep |
| ZX Spectrum | P4's own small one | 6 % | Fuse | 7 % | Same picture in both | Keep; Fuse if tapes matter |
| Neo Geo | gngeo | not measured | FB Alpha 2012 | 27-35 % (earlier) | Not compared; FB Alpha is our `fba` app already | Decide after a comparison |
| ColecoVision | smsplus | not measured | none | - | Same core as Master System, so probably striped too; not tried | Repair |
| Lynx, Neo Geo Pocket, Commodore 64, Game & Watch | P4's | not measured | none in its launcher | - | - | Keep |

## Why some are broken

Not weakness: they were written for a 32-bit processor. smsplus says `typedef unsigned long int uint32` (`sms/core/include/shared.h`), which has 8 bytes on ours, and it
draws 4 bytes at a time. That is the likely cause of the stripes; not proven by a repair. huexpress has the same kind of line; its cause is not looked into.
Phase 3 missed it because the tests' own small Master System game is too simple to show it.

## Versions

Most of RetroArch-PI's pins for these systems are from 2018 (Snes9x, FCEUmm, Gambatte, Genesis Plus GX, PCE Fast, ProSystem, Fuse). All of them were still being
changed upstream in 2026. A new port should take a current version and measure it again. Five needed a small change to build with today's compiler
(`-fcommon`; Snes9x 2018 two `const`).

## Licences

- GPL: FCEUmm, Nestopia, Gambatte, Beetle PCE Fast, ProSystem, Atari800, Fuse, gpSP.
- Non-commercial only: Snes9x in every version, also the P4's; Genesis Plus GX.
- The P4's Master System core mixes GPL with a non-commercial part, which may not be passed on together (`docs/STORE.md`); replacing it ends that.
