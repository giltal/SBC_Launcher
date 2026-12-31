# Decisions

| Date | Decision | Why |
|---|---|---|
| 2026-12-24 | One Linux process per app; lx-core never uses the GPU | A crash or GPU hang cannot take the menus down, and the GPU driver can load after home is visible |
| 2026-12-24 | OpenGL ES 2.0 is mandatory, OpenGL 2.1 optional | The Mali-450 has nothing higher |
| 2026-12-24 | P4 interfaces keep names, IDs and versions | One source tree for both machines |
| 2026-12-24 | Buildroot base, 2 s target from power to home | Owner's choice, for boot time |
| 2026-12-24 | Rockchip vendor kernel 6.1 first | HDMI on the ROCK 2F mainline port did not work when it was merged |
| 2026-12-24 | `THRD` v2: ask for a kind of core; core 0 is the fastest | A733-class boards; P4 apps already use core 0 and 1 |
| 2026-12-24 | Development board is a 2 GB ROCK 2F; 1 GB stays the minimum | It is the board the owner has. 1 GB gates run with memory limited at boot (`mem=1G`, to be checked on the board) until a 1 GB board is tested |
| 2026-12-24 | Version 1 is arm64 only; 32-bit boards come later | Owner's choice: one app format and one image to test |
| 2026-12-24 | gl4es only where the driver offers ES alone | Owner's choice. Phase 0, spike S5 still measures it against Mesa |
| 2026-12-24 | U-Boot is our own package: Radxa `next-dev-v2024.10` with memory set-up v1.14 and secure firmware v1.21 | The versions Armbian pairs with the vendor kernel. Buildroot's U-Boot package cannot make the first-stage image this branch needs |
| 2026-12-24 | A FAT boot partition holds the kernel; plain `Image`, not LZ4 | This U-Boot has no squashfs, and Armbian boots the same way. A PC can edit the settings. Both can change in the Phase 5 boot tuning |
| 2026-12-24 | GCC 14 instead of Buildroot's default 15 | The safer choice for a 6.1 vendor kernel and a 2017-based U-Boot; both build with it. 15 was not tried |
| 2026-12-24 | The dev image offers a console and network over USB-C, and keeps its boot logs | No serial adapter on the desk yet, and the ROCK 2F has no Ethernet |
| 2026-12-25 | The dev image takes a USB Ethernet adapter by itself; the owner will connect the board that way | SSH from the first boot without Wi-Fi settings. The dev image only: the release image must not run it before lx-core |
| 2026-12-25 | Menus go on plane Esmart2, not Esmart1 | The vendor kernel cannot set up Esmart1. S3 worked on Esmart2 and Cluster0; Esmart2 is the same kind of plane as the design chose, and Cluster0 stays free |
| 2026-12-25 | Mesa provides OpenGL 2.1 on the ROCK 2F by default; gl4es is an option per game, planned for Phase 2 | Owner's choice after S5: same pictures; Mesa is faster except for many separate `GL_POLYGON`s, which apps should send as triangles. gl4es is for games that cannot be changed. Widens the 2026-12-24 decision on gl4es |
| 2026-12-25 | App log lines come through a pipe on stdout, not through LOG messages | A crash keeps every finished line, `printf` needs no wrapper, and lx-core still reads them when the app is dead |
| 2026-12-25 | lx-run sends the 32-bit exit code in a message (EXIT) | Linux keeps 8 bits; RELAUNCH and OPEN_APP need all of them |
| 2026-12-25 | A screenshot is written by a child process | Writing the PNG inside lx-core cost a game several frames |
| 2026-12-25 | Open, for the owner: `DISP.info` reports the real 1920x1080 | P4 apps that draw at display size get small text on a TV. 1280x720 would suit them better, but then "1:1" is no longer one to one |
| 2026-12-25 | The mixer is a thread inside lx-core with real-time priority; everything else stays one thread | Sound must not wait for a screen or a control group. Buffer 30 ms |
| 2026-12-25 | Without a working sound output a clock drives the mixer | Apps keep their speed with the TV unplugged; the output is tried again every second |
| 2026-12-25 | lx-core gives unknown Xbox 360 style pads to the kernel's xpad driver itself | No kernel patch and no list of our own to keep |
| 2026-12-25 | HOME, or Select+Start for 1 s, ends the app until Phase 3 has the menu | There must be a way out with a pad alone |
| 2026-12-25 | What is pressed while an app is frozen never reaches it, also not when it is let go later | Menus must not leak presses into the game |
| 2026-12-25 | Later: wheel force feedback, `analog()` | No such device here to test with; the functions answer "not there" |
| 2026-12-28 | Wheels (Logitech G25 and its relatives) with force, as on the P4: the kernel's `hid-logitech`, rotation and strength per model in `gamepads_mine.txt` (`range=`, `spring=`) | The owner asked for it. The wheel itself was not here: tried with one made by uinput |
| 2026-12-25 | The P4's v1 games build with `sdk/v1compat/` in place of their `papp_syscalls.c` | That file is the P4's C library glue; glibc does the same here |
| 2026-12-25 | Doom's 32-bit music handle and its busy wait are put right by renaming functions at build time | The P4 source stays as it is |
| 2026-12-25 | DevLink is a program of its own, `lx-devlink`, and speaks the P4's protocol | lx-core stays small and never waits for a network; it is asked over the same socket as `lx-ctl` uses. Screenshots are a new format (2, PNG), so the P4's own tool cannot show them |
| 2026-12-25 | DevLink reaches files below `/sd` and `/usb` only, never through a link | It runs as root, and apps can write to `/sd` |
| 2026-12-25 | Our `papp.h` differs from the P4's in one place: `PAPP_MANIFEST` has C linkage in C++ | Without it a C++ app has no visible manifest. The P4 could take the same change |
| 2026-12-25 | The board makes the `/sd` partition itself, on its first start, from 2 GiB to the end of the card | The image stays small and fits every card. An exFAT already in that place is kept, so flashing a new image does not erase apps and saves. 2 GiB leaves room for the second system slot |
| 2026-12-25 | Everybody may write to all of `/sd` | exFAT has no owners. Apps already trust each other's folders on the P4 |
| 2026-12-25 | Start-up scripts wait for lx-core's first picture, at most 5 s | Nothing may delay it. Without a TV the board must still be reachable |
| 2026-12-25 | lx-core that fails five times at once is replaced by a login on HDMI | A way in without a network |
| 2026-12-25 | First kernel patch: the HDMI driver no longer reads the TV's data again while it switches the output on | The owner's TV does not answer then: 5 s of black screen. Mainline does not have that read |
| 2026-12-25 | Phase 3 (home and menus) comes before Phase 2 (GPU) | Owner's choice. First home and HOME menu, then file picker, controller mapping, start at boot, Wi-Fi, Bluetooth, Store |
| 2026-12-25 | LVGL 9.6.1 draws the home screen inside lx-core, on the CPU, in ordinary memory at 1280x720; changed areas are copied to one of two buffers and the display enlarges them | Same library and look as the P4. A press is drawn in 2 to 4 ms on the ROCK 2F, and idle costs nothing |
| 2026-12-25 | The HOME menu is a second LVGL screen with alpha on the plane `menu_plane`; without such a plane HOME ends the app as before | The frozen app's picture is not touched, so the menu also opens over a hung app |
| 2026-12-25 | `lx-scan`, a program of its own without rights, reads the card: manifests and `icon.png`; lx-core only gets finished records | Anybody can put files on the card. A bad PNG or a slow card must not hurt or hold up the launcher |
| 2026-12-25 | Buttons that are held when an app starts are not for the app, until let go | The A that starts a game would be its first shot |
| 2026-12-25 | The launcher's settings are in `/data/launcher.conf`, not on the card | They are there before the card is, and stay with the board |
| 2026-12-25 | The keyboard on the screen shows when the screen was opened with a pad, also if a real keyboard is there | Receivers of wireless pads say they are keyboards (8BitDo) |
| 2026-12-25 | lx-run reads the folders and decides what is in a list (UI v6); lx-core only draws it and says what was chosen | The app's own rights apply to what it can list, a slow card cannot hold up the launcher, and lx-core never reads names from the card |
| 2026-12-25 | A list reaches lx-core as a memory file it copies before use | An app cannot change it while it is read |
| 2026-12-25 | Zipped games: lx-run puts its own `fopen` and `stat` in front of the C library's and unpacks into memory | The P4 does the same; the emulators open the path they were given. zlib is loaded only then, so its names cannot clash with an app's |
| 2026-12-25 | The picker makes the folder for saves (`save_dir`) when a file is chosen | On the P4 it is on every card; the NES emulator ends with a crash if it is missing |
| 2026-12-25 | An app opened by another returns to it if it ends with code 0 or cannot start, otherwise to the home screen | As on the P4 |
| 2026-12-25 | The tests make their own small games for NES, Game Boy and Master System | No games may be in the repository, and none are needed to test |
| 2026-12-25 | Settings -> Controller writes the P4's `gamepads_mine.txt`, one line per model; the controller is drawn from shapes, not from the P4's pictures | The same card works in both. Shapes stay sharp on a TV, and lx-core opens no picture files |
| 2026-12-25 | While buttons are being set, holding any button for 2 s stops it, and HOME is a button like the others | With a pad alone there must be a way out, and which button is HOME or B is not known yet |
| 2026-12-25 | Start at boot: the P4's `config/autostart.txt`, 2.5 s in which any button keeps the launcher | Same card on both. One press instead of the P4's extra menu: the app's tile is one more press away |
| 2026-12-25 | The app for the start starts once per start of the board (`--once /run/lx-core.once`) | When lx-core itself has to be started again, the app may be the reason. A board that hangs with the app is left by pressing a button after the next power-on |
| 2026-12-25 | Wi-Fi: wpa_supplicant keeps the networks in `/data/wifi.conf` (root only); lx-core talks to its control socket, and only while the settings or the Wi-Fi screen are shown | Several networks instead of the P4's one, and the password is not on the card. A `config/wifi.txt` from a P4 card is taken over once, not written back |
| 2026-12-25 | With a cable and Wi-Fi at the same time, the cable is used | It is faster and does not drop |
| 2026-12-25 | Bluetooth: a helper, `lx-bt`, talks to BlueZ over D-Bus, and runs only while the settings or the Bluetooth screen are shown | lx-core stays free of D-Bus. What is paired connects again without the helper: BlueZ and the kernel do that |
| 2026-12-25 | Only the device chosen on the screen may pair; there is no "visible" mode | Nobody near can put a keyboard on the board |
| 2026-12-26 | Phase 2 (GPU) starts, on the owner's word; the new image is flashed later | The GPU work can be tried from memory |
| 2026-12-26 | lx-run loads EGL, GBM and Mesa when an app first asks for the GPU, and asks the driver what it can do | A 2D app costs nothing, and nothing about the GPU is written down that could be asked |
| 2026-12-26 | lx-core waits for the GPU itself and gives a picture to the display only when it is finished | Handed to the kernel unfinished, a GPU that hangs would also hold up the menu |
| 2026-12-26 | Swap interval 0 shows the newest *finished* picture, and an app then has four buffers, not three | With three it would have to wait, and "newest" alone might never be finished |
| 2026-12-26 | Swap interval 2 is counted by lx-core, by showing the same picture again | No timer, and right on every refresh rate |
| 2026-12-26 | The SDK has one file of forwarders for OpenGL ES 2.0 and 2.1, looked up on the first call; `papp_build.py` adds it by itself when an app calls GL | No choice to make when building, and the linker leaves out what is not called |
| 2026-12-26 | Compiled shaders are kept in `/data/shaders`, at most 32 MB, shared by all apps | The root is read-only. Apps already share a user and the card |
| 2026-12-26 | Only the GPU's device node is open to apps, not the display's | An app gets a descriptor for display buffers from lx-core, without rights over the display. Mesa therefore writes one harmless line, "failed to open /dev/dri/renderD128", into every GL app's log |
| 2026-12-26 | The Store is built, as proposed: files in a GitHub release, a list signed by the owner on their PC, first only apps that were played | The owner's word. `docs/STORE.md` |
| 2026-12-26 | The list is text with the signature in its first line, not JSON with a second file | One file cannot be half replaced, and no JSON reader is needed on the board |
| 2026-12-26 | All icons are one file | A release holds 1000 files, and one download is quicker than fifty |
| 2026-12-26 | libcurl with OpenSSL, not mbedTLS | OpenSSL is in the image already, for Wi-Fi |
| 2026-12-26 | An app opens the Store with UI `open_store`; it is no longer "unsupported" | As on the P4 |
| 2026-12-26 | Phase 4 starts with the e3d engine, on the owner's word; flashing waits | |
| 2026-12-26 | e3d's GPU drawing lives here, in `sdk/e3d/`, and `papp_build.py` puts it under the engine's own calls. No `e3d_begin_gl` as in the architecture | Every e3d game gets it with not one line changed, start-up and frame call included, and the engine's repository stays as it is |
| 2026-12-26 | A game's texts and menus stay 2D drawing by the CPU, laid over the GPU's scene; one colour (0xE81E) marks where the scene shows | Games draw and darken directly in the picture's memory. The alternative was to rewrite each game's texts |
| 2026-12-26 | e3d draws three times the board's `safe_size` in pixels | It has no textures. Measured: 60 fps at 1200x720, 50 at 1600x960 |
| 2026-12-26 | The home screen follows the P4's: the Store first, then folders and apps in the P4's order, and an icon for every emulator, also one whose folder has none | The owner's word |
| 2026-12-26 | The large emulators are libretro cores at the versions RetroArch-PI pins, each one an ordinary app with our own host in it (`docs/EMULATORS.md`) | The owner asked for RetroArch-PI's emulators. With RetroArch itself there would be a second menu, a second set of button settings and one program that must be right for all |
| 2026-12-26 | Emulators' GPU cores draw through `papp_gpu` like every app | They get no rights over the display |
| 2026-12-26 | MAME and FB Alpha are not put in the Store | Their licences forbid any use for money. The owner can still have them on a card |
| 2026-12-29 | **They are, with SNES, Genesis, Master System and Game Gear** (the owner; replaces the line above) | Their licences allow giving them away. Conditions: free of charge, licence text inside the app, source linked, MAME's notice shown, no donations asked for with FB Alpha. Selling boards with them needs the authors' leave |
| 2026-12-27 | Mesa's Lima driver gets a patch of ours, `os/patches/mesa3d`, through Buildroot's own patch folder | Half of the Dreamcast's drawing thread was spent there. Every GL app gains |
| 2026-12-27 | System updates over the network now, not in Phase 5, on the owner's word | Flashing lost the owner's exFAT partition with all apps and games |
| 2026-12-27 | `lx-update` in place of RAUC | One key for the owner, the Store's; no D-Bus; the board's U-Boot needs a script of ours in any case. `docs/UPDATE.md` |
| 2026-12-27 | The kernel of an update has a small FAT partition of its own; partition 1 is written once, for the boot script | A power cut while a kernel is written must not reach the boot script |
| 2026-12-27 | An app asks for the processor's clock in its record, `papp_module_t.clock`, in place of `reserved[0]`; only the least is raised, by lx-core, and not the GPU's | Most apps need nothing; apps get no rights over clocks; heat still slows it down; raising the GPU's clock while it is off can freeze the chip |
| 2026-12-27 | "Game menu" in the HOME menu presses a button the app names in its record, `papp_module_t.menu` | Works with the P4's emulators, source unchanged; SNES, Genesis and Neo Geo open theirs only by touch, so they had none here; X and Y stay with the game |
| 2026-12-28 | NES, SNES, Genesis, Master System, Game Gear and PC Engine are libretro cores in place of the P4's, at the versions of the day, not RetroArch-PI's of 2018 | The owner's word, after `docs/EMULATOR_COMPARISON.md`: the P4's showed nothing or stripes in many games. Snes9x in full, not the 2005 one: the board has room for it. Saves are `.state`: the P4's `.sav` is another format |
| 2026-12-28 | Arcade games' full names: the emulator app carries the list of its core and writes the `gamenames.txt` the picker already reads | No change to the launcher or the image, and the names are those of the sets the core knows. A file without the app's first line is the user's and stays |
| 2026-12-28 | On a new system the setup pairs the nearest controller in pairing mode without a question, and gives it the PlayStation layout when nobody presses a button for 30 seconds | The owner's word: without a controller there is nothing to answer with. Only controllers, and only while the setup has none; everywhere else pairing is asked for. `docs/SETUP.md` |
| 2026-12-28 | The launcher looks for a controller, and pairs one, whenever it is on the screen for 10 seconds with no controller and no keyboard | The owner's word: without a controller there was no way to the Bluetooth page. Widens the rule above: no longer only during the setup. A key or the mouse sends it away |
| 2026-12-29 | ESP-NOW for apps, with the board's own Wi-Fi and two small patches of ours: kernel and Wi-Fi driver | Owner's word after spike S6. A program of its own, `lx-espnow`, has the radio while the app runs, so apps get no rights over the network and lx-core does not wait for it (`docs/ESPNOW.md`) |
| 2026-12-30 | When the first player's pad goes, the only one left becomes player 1; one that has played in the running app waits 5 s | Games listen to player 1. The wait is for a first player whose pad only dropped out for a moment |
| 2026-12-30 | On the A733 boards a USB network adapter runs at USB 2 speed | At USB 3 speed its noise drowns Bluetooth and Wi-Fi: measured (`docs/A733.md`) |
| 2026-12-30 | An imager of our own for Windows, in C# for the compiler Windows has | Owner's wish: other imagers write over the partition table, and the games' partition is gone from it until the board starts. One small file, nothing to install (`docs/IMAGER.md`) |
| 2026-12-30 | Wi-Fi: good 5 GHz (-70 dBm) always; weak 5 GHz (to -86) only on boards with `bluetooth_stops_24ghz`; there a note for 2.4 GHz with a Bluetooth pad | The owner's rule, adjusted: the ROCK 2F's Wi-Fi stops on 2.4 GHz beside a pad and runs on weak 5 GHz; the Zero 3W's runs on 2.4 GHz. Not tied to the pad: each move costs seconds. -70 is a first value, not measured |
| 2026-12-30 | A game with a choice of resolution offers what `safe_size` of the board's profile allows, and starts with the most | Owner's wish, for faster boards to come. No game needs to know a board: Dustline HD has 1024x768 on the Zero 3W and stays at 640x480 on the ROCK 2F |
| 2026-12-30 | Covers in the file picker: from `covers/<system>/` on the card, read by `lx-scan --cover` without rights, one at a time, once the bar rests; nothing is downloaded by the board | A bad picture must not hurt the launcher, which is one thread; the pictures are the owner's |
| 2026-12-31 | ESP-NOW on all three kinds of board. A board's profile says the largest packet its chip sends (`espnow_max`), and `send()` refuses more | Owner's word. The Zero 3W's chip loses packets over 1420 bytes without a word; P4 apps have `max_len` to ask, so the ABI stays as it is |

## A second chip: Allwinner A733 (2026-12-28)

- **One system for the chip, one card image for each board.** The boards differ in the device tree and in where the firmware lies, not in the system.
- **MBR and no second place for a system.** The firmware lies in sectors 16 to 65039, where a GPT and our slot record would be. `lx-update` therefore writes only to
  cards with a GPT, and says so on others. Two places need GRUB to choose between them; that comes after the board has started once.
  **Done 2026-12-29:** both systems inside partition 2, the second one as a piece cut out by the kernel (`dm-mod.create`). Not an extended partition: that would give `/sd` another
  number, and a card that is flashed again has to find its games in the old place. Not files on partition 1: a FAT that is written to when the plug is pulled can lose everything on it.
- **Start-up scripts are shared** (`os/board/common/`). What differs is in `/etc/sbc-board.conf` of each board.
- **Kernel and Mesa from patched trees** (`os/board/a733/sources.sh`) and not Buildroot's own: the chip is in neither yet. Mesa's patches are those of
  speed-dreams-console, measured there on this GPU.
- **The finished card is never published**: it holds Orange Pi's own first loader and Wi-Fi firmware. `card.sh` makes it from the owner's copy of their image.
- **Wi-Fi driver**: the version we already use, its SDIO half, instead of a second older one with linux-a733's patch.

## A third chip: Raspberry Pi 4 (2026-12-30)

Decided while the owner slept, no board connected; his to change.

- **The firmware chooses the system (`tryboot`), no U-Boot.** U-Boot would be one more start-up step and one more thing to go wrong. Price: one try in place of three (`docs/UPDATE.md`).
- **The partitions are the ROCK 2F's**, GPT included, so SBC Imager, `firmware.py` and the setup need no change. The kernel partitions 5 and 7 have the type "basic data", as a firmware expects, and the mark that keeps Windows from giving them letters.
- **The status LCD shows the running game's cover and some values, and nothing else** (the owner's word; the model is RetroArch-PI's `lcdinfo`). A program of its own, `lx-panel`, starts late, gives up all rights, and
  has `lx-scan --cover` read the picture. lx-core skips such a display by its driver's name and its connector type (SPI), on every board.
- **A power button shuts down**, on every board that has one as a device of its own. The power keys of keyboards and TV remotes do nothing, so that no one ends a game by accident. A running app gets 3 seconds to end.
- **cma-256 and `hdmi_ignore_hotplug=1`** as RetroArch-PI has them, measured there on the owner's board.
- **ESP-NOW is on** since 2026-12-31, on the owner's word, with a patch of ours for brcmfmac. It was left off first because "the firmware does not send such frames". That was wrong: only the driver refused them (`docs/ESPNOW.md`).
- **`safe_size` 1024x768 is a guess** until measured.

## Proposed changes to interfaces shared with the P4

- `abi/thrd_v2.patch`. The P4 Launcher must add a `cpu_info` (two equal cores) and a `set_affinity` that
  returns `PAPP_E_UNSUPPORTED` before it reports `THRD` version 2.

## Proposed, waiting for the owner

- **How a game asks for gl4es** (Phase 2): bit 0 of `papp_gpu_cfg_t.flags`, `PAPP_GPU_TRANSLATED`, valid only with `PAPP_GL_21`: "this game sends many
  separate polygons and cannot be changed". Where there is no gl4es, `create` ignores the bit and Mesa draws. lx-run would load `libGL` of gl4es
  over an ES 2.0 context. Only our own `papp_abi_sbc.h` changes. Not built: there is no such game yet, and S5 shows Mesa ahead in all other cases.
  Until then `flags` other than 0 is refused, so the bit is free.
