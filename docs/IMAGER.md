# SBC Imager: a new system on a card, with the games kept

A Windows program, `imager/`. Raspberry Pi Imager and balenaEtcher write an image over the start of a card with its partition table, and the games' partition
is gone from the table. (The files are not: `sbc-sd` puts it back on the board's next start. Until then Windows does not show them, and a tool that also clears the
card's end can damage them.) This one writes the system only, and the table keeps the games' entry.

    imager\build.cmd            # -> build\imager\SBC-Imager.exe, one file. Needs nothing: the compiler is part of Windows

Start it, choose the image (`.img`, `.img.gz`, `.zip`) and the card, look at the two pictures of the card, Write. Windows asks for an administrator: nobody else may write to a card outside its partitions.

| Choice | System | Settings (`/data`) | Games (`SBC`) |
|---|---|---|---|
| Replace the system, keep the games | new | new: the setup starts again | stay |
| the same, with "Also keep the board's settings" | new | stay | stay |
| Erase the whole card | new | new | erased; the board makes an empty partition |

- The boot partition is always new. What was put there by hand (`authorized_keys`, `wifi.txt`, `sbc.env`) has to be put there again. With the settings kept, SSH keys and Wi-Fi are in `/data` already.
- An Orange Pi Zero 3W needs `card-zero3w.img`, with the firmware. `sdcard-zero3w.img` has none, and the imager says so.
- Settings can be kept when `data` lies in the same place in the image: for A733 cards, from images of 2026-12-29 22:00 on.

## Rules it follows

1. A partition behind the image's end stays, whatever is in it. An image that would reach into an exFAT or NTFS partition is refused.
2. All writes go through one function, which refuses any that touches a kept partition. Before that, the whole plan is checked, and the new table is read back from it.
3. The table is written last, after the system was read back and compared. When the power goes before that, the old table still names the games: write again.
4. The start, middle and end of what is kept are compared before and after.
5. `kernel_a`, `system_b` and `kernel_b` of a ROCK 2F card are not kept, and their first MiB is cleared: `boot.cmd` looks for a kernel in `kernel_a` first, and would start the old one with the new system. The next update makes them again.
6. Games that no table names, after another imager, are found at 2 GiB by exFAT's own checksum, and get their entry back.
7. Only removable USB media and built-in card readers are offered, never the disk Windows is on. External hard disks are not shown.
8. The old table is saved in `%LOCALAPPDATA%\SBC Imager\tables` each time.

Refused: a card from an Orange Pi for a ROCK 2F image. There the games fill the card to its very end, where the ROCK's kind of table (GPT) needs its copy. The other way round works.

A RetroArch-PI card is refused too: its games are inside an extended partition and fill the card to the end, and the space before them is too small for a second system. Copy the files to the PC, erase, copy them back.
For that `imager-cli.exe write games <image> disk:<number>/<bytes>`, as administrator, erases the card and gives it the games' place at once (GPT images only). Format it as exFAT in Windows, label `SBC`, and fill it before the first start; `sbc-sd` keeps it. `imager-cli.exe list` shows the cards.

## Files

`Core.cs` tables, plan, writing. `Disks.cs` Windows' disks. `Ui.cs`, `Window.xaml` the window. `Cli.cs` the same without a window, for the tests. C# 5, because the compiler in Windows knows no newer one.

## Tests

    imager\build.cmd test
    python tests\imager.py [real image ...]       # on Windows: cards that are files. Tables are also read by sfdisk and sgdisk, if there is WSL
    os/test/imager-qemu.py ...                    # in WSL: a used card, written again, starts in the emulator with its games

Not covered by them: locking and writing a real card (`DiskCard` in `Disks.cs`). Tried once by the owner on 2026-12-30: a used 64 GB card of a Zero 3W in a USB reader, games and settings kept (`docs/A733.md`). Not yet: a ROCK 2F card, erasing.
