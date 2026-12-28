# The first start, and a launcher without a controller

A card with a new image opens the setup by itself. It is in `core/ui.c`; `sbc-launch` turns it on with `--setup /run/card.txt`.

| Step | What happens | Goes on |
|---|---|---|
| 1 Memory card | `sbc-sd` makes the exFAT partition, or finds the one that was there. Then a folder for each system is made in `/sd/roms` | by itself; an error says why |
| 2 Controller | Only when there is none. Bluetooth searches, and the nearest controller in pairing mode is paired by itself. One that refuses is asked again after 5 seconds. A USB controller works too | by itself; a keyboard or mouse can go on without |
| 3 Its buttons | A press on any button starts the questions, one for each button | after 30 seconds without a press, with the PlayStation layout |
| 4 Welcome | Start, or Skip setup | |
| 5 Time zone | | |
| 6 Network | A cable needs nothing; else the Wi-Fi list, or no network | |
| 7 Clock | From the internet; set by hand when it does not come within 15 seconds | |
| 8 System | Only shown for long when a newer one is out. After its restart the setup goes on | by itself |
| 9, 10 Apps | The Store by category, tools ticked. What fails is passed over and named at the end | |
| 11 Ready | Where games go, how to open the menu | |

- **Without a controller, any time.** When the launcher is on the screen for 10 seconds and there is no controller, no keyboard and nobody uses a mouse, step 2 opens by itself, without the rest.
  A controller that was used here comes back when it is switched on, and the screen goes. A new one is paired and asked for its buttons. Not while an app runs. A key or the mouse sends it away until a controller was there again.
- A controller that is known here and near but does not come within 8 seconds is connected to once, then forgotten and paired anew: it was paired with something else since.
- Without a network, steps 8 to 10 are left out.
- A controller that is lost for 5 seconds during the setup brings step 2 back, then the step it was on.
- The setup stays on step 2 until the pairing is over, also when the controller's buttons are there already: to leave would break the pairing off.
- A game from the Store goes into the folder Games, an emulator into Emulators, by its category (`home_of()` in `core/lxstore.c`).
- PlayStation layout: the launcher's own order for a controller it does not know. A line for the model in `gamepads.txt` still wins.
  One with a line in `/sd/config/gamepads_mine.txt`, which flashing keeps, is not asked again.
- `/data/setup.txt` holds the step, then `done` or `skipped`. Flashing erases `/data`, so a new image means a new setup.
- A system that has a `launcher.conf` but no `setup.txt` was in use before there was a setup: it gets none. Settings, "Run setup" opens it any time.
- `/run/card.txt`: `looking`, `making`, `ready` or `failed <why>`.

Tests: `tests/ui_setup.py` with stand-ins for Bluetooth, Wi-Fi, updates and the Store; `os/test/boot-qemu.py` starts the real image on an empty card.
