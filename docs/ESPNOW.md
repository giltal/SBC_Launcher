# ESP-NOW for apps

`PAPP_IF_ESPN` works as on the P4, with the board's own Wi-Fi: an app written for the P4 needs only to be built again. ROCK 2F (AIC8800 on USB). Built 2026-12-29.

## How it works

1. The app's first call sends `LX_RADIO` to lx-core, which starts `lx-espnow` (`core/lxespn.c`) with a socket to the app. From there lx-core is out of it.
2. `lx-espnow` runs as root and ends with the app. The app gets no rights over the network: it can only send and receive ESP-NOW.
3. Packets go through a Wi-Fi Direct device kept on the channel in stays of 0.4 s, the way of [RPINOW](https://github.com/chrmlinux/RPINOW) (MIT).
4. `run/espn.c` holds the queues: 16 to send, 64 received, 32 reports.

A board has it if its profile says `[radio] espnow`: the Wi-Fi driver's setting, a file in `/sys`, or `none`. Without it `info()` says `present = 0`.

What it needs in the system, both open for ESP-NOW only:
- `os/patches/linux/0002-…`: the kernel lets a Wi-Fi Direct device send Espressif's packets.
- `os/package/aic8800-usb/after/espnow.patch`: while the setting `espnow` is 1, the chip also takes packets sent to all, and does not go deaf for
  Bluetooth. `lx-espnow` sets it at `start()` and puts it back at `stop()`.

## Different from the P4

| | Here |
|---|---|
| Encrypted peers | `add_peer` says `PAPP_E_UNSUPPORTED`: nothing goes out readable that should be secret |
| `set_rate` | Accepted, without effect: the driver chooses |
| Joined to a Wi-Fi network at 5 GHz | `joined` = 0 and `start()`'s channel counts; the radio goes to and fro: about 3 % lost, and the network slow meanwhile. A game must send again what matters, or use `set_only` |
| Not on a network | The search for known networks stops between `start()` and `stop()` |
| A packet that comes twice (our acknowledgement was lost) | Given to the app once |

## Raspberry Pi 4: looked into on 2026-12-31, not built, not tried on a board

It can work with the board's own Wi-Fi and the firmware that is in our image (CYW43455, 7.45.265, FWID 01-b677b91b). Two others measured that on boards with the same chip:
[a Pi 3A+](https://github.com/chrmlinux/RPINOW/issues/1) (kernel 6.18.65, an ESP32-C6 beside it) and [two Pi 3B+](https://github.com/fughilli/splanc/pull/533) (kernel 6.12.87). RPINOW lists the Pi 4 as verified.

| Theirs, not ours | |
|---|---|
| Network on the same 2.4 GHz channel | sent to one 100 %, sent to all 90 to 94 % |
| Network at 5 GHz | about 42 % received: one radio goes to and fro. Our ROCK 2F loses 3 % |
| One send | about 50 ms in the driver as it is; about 3 ms with the wait taken out (measured on a Zero W) |
| Wi-Fi's power save on | 3 of 40 received: it must be off |
| Monitor mode | not in this firmware |

Only the host stops it, in two places: cfg80211 (`os/patches/linux/0002-…` opens that, but the Pi 4 image does not have it) and brcmfmac's `brcmf_p2p_send_action_frame` ("Unknown Frame").

To do:
1. The Pi 4 gets patch 0002, and one of ours for brcmfmac: let Espressif's packets through; send once, not five times; no 40 ms wait before; "no acknowledgement" ends the wait
   (else 2 s for each packet sent to all, or to somebody who is away); pass on the signal strength. RPINOW's `src/gate/gate.patch` shows all but the last.
2. Profile: `[radio] espnow = "none"`. `lx-espnow` turns Wi-Fi's power save off while it is on.
3. `lx-espnow`: this driver gives every sent packet the number 0 and answers before the call returns; a second stay is not longer while one runs. By reading, both fit already; a test for it.
4. At a 5 GHz network: a game should use `set_only`, or the board joins at 2.4 GHz. To be measured.
5. On the board, with a P4: `espnow_test ping|pong|flood`.

Not taken: nexmon (changed firmware: monitor mode, but fragile and outside the radio's approval), a USB Wi-Fi stick or an ESP32 beside it (more to buy).

## Do not

- remove the Wi-Fi Direct device during a stay, or use monitor mode: either crashes this driver. `lx-espnow` leaves the device there.
- say that another board has ESP-NOW before it was tried: the A733 boards use another half of the driver, which is not patched.

## Tests

- `tests/espnow.py` (part of `tests/host/run.sh`): the rules, against a made-up radio; also the P4's own test app.
- `os/test/espnow.sh`: the finished image in an emulator, between two simulated radios.
- On the board, with a P4 beside it: `espnow_test ping|pong|flood`; numbers in `docs/FACTS_ROCK2F.md`.
