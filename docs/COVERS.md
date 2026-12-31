# Covers in the file picker

An emulator's list of games shows the cover of the game the bar is on, right of the list, as on the RetroArch-PI.

- On the card: `covers/<system>/<name of the game's file without extension>.jpg` or `.png`, beside `roms`. `roms/nes/Zelda.nes` has `covers/nes/Zelda.jpg`. Folders below `roms/nes` make no difference. 512 points on the longer side are plenty.
- A system without a folder there has the wide list, as before. A game without a cover, or with one that cannot be read, shows none.
- `sdk/tools/covers.py` on a PC fills that folder from pictures you have already, for example a RetroArch-PI card: the same name first, then the same title. It downloads nothing. The pictures are not ours: never commit or publish them.

How it works: lx-run puts the name of the folder and of each picture into the list (`lx_ask_t.covers`, `lx_ask_item_t.cover`). When the bar rests for 0.12 s, lx-core starts `lx-scan --cover` (`core/cover.c`), which has no rights,
reads the file and writes the pixels, made to fit, into a file in memory. lx-core never opens a picture itself, and does not wait. The cover before stays, dimmed, until the new one is there.
Test: `tests/ui_ask.py --part covers`, in `tests/host/run.sh`.
Zero 3W, 2026-12-30, from memory, not installed: SNES, Genesis and Nintendo 64 with the owner's covers; 22 ms a cover, lx-core at 29.8 MB after three lists, 29.8 MB without covers.
Installed 2026-12-31 (2026.12.31-0051): the first game's cover was read but not drawn until a button. Fixed from 2026.12.31-1104 on; seen on the Zero 3W from memory, SNES and NES.
