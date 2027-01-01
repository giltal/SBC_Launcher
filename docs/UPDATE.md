# System update

The board replaces its own system, over the network, with the card in it. `/sd` (apps, games, saves), the settings and the running system
are never written to. Built 2026-12-27.

## On the card

| Partition | Holds |
|---|---|
| 1 `boot` | boot script, `sbc.env`, SSH keys; also the first kernel of system a, as it was flashed |
| 2 `system_a`, 5 `kernel_a` | system a |
| 6 `system_b`, 7 `kernel_b` | system b |
| 3 `data`, 4 `sd` | shared by both |

5 to 7 fill the gap before 2 GiB. The first update makes them; a copy of the old table is in `/data/partitions-before-update.txt`.

### Boards with the A733

Their firmware lies where a GPT and the slot record would be, and an MBR has four places. So partition 2 holds everything of both systems, in sectors from its start:

| 0 | 1048576 | 1179648 | 2228224 | 2359296, 2359304 |
|---|---|---|---|---|
| system a | its kernel and device trees | system b | its kernel and device trees | slot record, copy |

The same numbers are in `os/board/a733/genimage.cfg`, `grub.cfg` and `core/lxupdate.c`. The card has this from the first flashing on; one flashed before 2026-12-29 22:00 has not (and one before 2026-12-30 has no `lxcount.efi`),
and says so. System b has no partition: the kernel cuts it out of partition 2 (`dm-mod.create=` in `grub.cfg`) and `/` is `/dev/dm-0`.
The slot record is a GRUB environment block of one sector: which system starts, which one is on trial, and the number of that trial.

**Who counts the tries.** This firmware (edk2-a733) refuses every write to the card, on purpose; found on the Zero 3W on 2026-12-29, where GRUB's `save_env` had left the
record as it was. It does keep settings of its own. So GRUB starts `lxcount.efi` (`os/board/a733/count/`, 8 KB), which counts in the UEFI variable `LxTry` and ends; GRUB goes on.
If that fails or was the third try, the old system starts. Linux only reads the variables. `LxKeeps` becomes 1 at the first start and 2 at the second, if it was still there:
only then does `lx-update` install something, for without it there would be no way back.

A card flashed between 2026-12-29 22:00 and 2026-12-30 gets this over the network: `os/board/a733/loader.sh`, run on the board with the three files of the new image, then two
restarts, then the `lx-update` of the new image from `/tmp`. Tried in the emulator (`SLOTS_OLD=` in `os/test/slots-qemu.py`), and on a Zero 3W on 2026-12-30, from 2026.12.29-2317.

### Raspberry Pi 4

**Not started on a board yet** (`docs/RPI4.md`); what follows is tried in the emulator with a stand-in for the firmware. The partitions are those of the table above, with one difference: 1, 5 and 7 are FAT
partitions with everything the firmware needs (its own files, kernel, device tree, command line), and the firmware itself chooses. There is no boot script.

- **`boot_partition=N` is not the partition's number.** On a GPT the firmware counts only partitions of the kinds "Microsoft basic data" and "EFI system": 1 boot, 4 `sd` (exFAT, counted all the same), 5 and 7 are its 1, 2, 3 and 4.
  And it does not get past one whose first sector is empty. Measured on a Pi 4 on 2027-01-01 (its boot chip's program of September 2026): 7 started partition 1; 4 did nothing while partition 5 was empty, and started partition 7 once 5 had
  a first sector. So `lx-update` writes 3 and 4, and gives the unused one of 5 and 7 an empty file system.
- `autoboot.txt` on partition 1 names the partition that starts, and under `[tryboot]` the one to try. The firmware reads `[tryboot]` only after a restart that asked for it, and forgets that wish at once.
- `lx-update last` is init's last step before a restart. If a new system waits, it sets that wish (mailbox tag 0x00038064). So there is **one** try, not three: any other restart, a hang with
  the plug pulled, or a panic gives the old system. Shutting down is not a try; the new one waits for the next restart.
- `sbc-healthy` then writes the new partition into `autoboot.txt`. It is written in place, one sector, padded to 480 bytes: a power cut leaves the old text or the new one.
- If `autoboot.txt` cannot be read, the firmware starts partition 1, which is system a as it was flashed. If system a was updated since, partition 1's kernel then has a system of another version:
  its modules are missing, so no Wi-Fi or Bluetooth; `lx-update` installs nothing and says so. Flash the card again then, the games stay.
- `user.txt`, the user's own lines, is read from the partition that starts. `lx-update` copies the one on partition 1 there, at an update and when it has changed; a change therefore counts from the second start on. Empty lines are left out on the way: until 2027-01-01 a line added at the end of the file, behind the ones that fill it up, was lost.
  Do not update while `cmdline=shell.txt` is in it: the launcher does not run then, so the new system cannot prove itself and is taken back.
- The slot record stays as on the ROCK 2F, for `lx-update` only. The board's profile asks for all this with `tryboot = true`.
- The boot chip's own program (EEPROM) is not updated. It must know `tryboot_a_b`: from 2022 on, to our knowledge. An older one starts partition 1 for ever.

## What happens

1. `lx-update` gets the signed description and checks it with the keys of the Store. It must be for this board and newer.
2. It writes kernel and system to the places that are not in use, and checks SHA-256 twice: of the download, and read back from the card.
3. It writes the slot record: "a is good, try b, 3 tries". Only now does the new system count.
4. After the restart `boot.cmd` (A733: `grub.cfg`) counts the try down, then starts it.
5. `sbc-healthy` waits until the launcher has run for about 20 s with `/data` and `/sd` there, then makes the new system the good one.
   If that does not happen within 3 minutes, or the kernel panics, the board restarts. After three tries the old system starts, and Settings says so.

A kernel that hangs without a panic needs the plug pulled; that counts as a try too. U-Boot, GRUB and the firmware are not updated.

**The slot record**: single sectors in U-Boot's format (checksum, then `lx_slot`, `lx_try`, `lx_left`), before partition 1, where flashing clears them.
0x7000 is the record and 0x7008 a copy. 0x7001 to 0x7003 are what the record becomes after each try, made beforehand: the board's U-Boot (2017.09)
can check a sector's checksum but cannot make one of that size.

## For the user

Settings -> System update. For a developer: `lx-update status`, `lx-update back` (the other system again).

## Making one

    os/build.sh dev
    python3 sdk/tools/firmware.py make OUT os/output/dev/images --board rock2f --text "What is new"
    python3 sdk/tools/firmware.py sign OUT --key store-key.pem          # the owner, with the key of the Store
    python3 sdk/tools/firmware.py publish OUT --yes                     # release system-rock2f

Without publishing or signing, from a PC over SSH: copy the files of `make` to a folder in `/tmp` of the board, `system.txt` renamed to `system.lxu`, then
`lx-update install --unsigned <folder>`. Only root can do that.

What anybody may download must not tell about the PC it was built on: `build.sh` and `post-build.sh` take out names and folders, and
`check-image.sh` looks for them and for keys. The system is a development one: a login at the board itself needs no password.

## Tests

`os/test/slots-qemu.py`, started by `os/test/run.sh`: real U-Boot, our boot script, whole image. A card whose boot script knows one system only, two updates in a row, back, a system that cannot start, one whose
launcher is missing, the plug pulled while installing, a damaged record, wrong key, wrong board, older version, damaged download. `tests/ui_sysup.py`: the screen and the tool.

For the A733 the same parts, without the old card, with the real GRUB and the board's own kernel, and QEMU's UEFI, once with settings that it forgets: `os/test/a733.sh`.
That UEFI writes to the card, the board's does not: what is only tried here is not yet true there.

For the Raspberry Pi 4 (and 5, with `BOARD=rpi5`) `os/test/rpi4.sh`, with the board's own kernel and `pifw.py` in place of the firmware; `tests/tryboot.py` for the files alone.

## Why not RAUC

The first plan. It needs a second signing key and certificate for the owner, D-Bus or a build with its own network part, and a script for this
U-Boot all the same, which can neither save its settings nor count. `lx-update` uses the key the Store has. RAUC is still in the image, unused.
