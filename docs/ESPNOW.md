# ESP-NOW for apps

`PAPP_IF_ESPN` works as on the P4, with the board's own Wi-Fi: an app written for the P4 needs only to be built again. ROCK 2F (AIC8800 on USB) since 2026-12-29, Zero 3W (AIC8800 on SDIO) since 2026-12-31; built in for the Raspberry Pi 4, not tried there.

## How it works

1. The app's first call sends `LX_RADIO` to lx-core, which starts `lx-espnow` (`core/lxespn.c`) with a socket to the app. From there lx-core is out of it.
2. `lx-espnow` runs as root and ends with the app. The app gets no rights over the network: it can only send and receive ESP-NOW.
3. Packets go through a Wi-Fi Direct device kept on the channel in stays of 0.4 s, the way of [RPINOW](https://github.com/chrmlinux/RPINOW) (MIT).
4. `run/espn.c` holds the queues: 16 to send, 64 received, 32 reports. `lx-espnow` gives the chip 4 packets at a time.

A board has it if its profile says `[radio] espnow`: the Wi-Fi driver's setting, a file in `/sys`, or `none`. Without it `info()` says `present = 0`. `espnow_max` is the largest packet the chip sends: `info()` says it in `max_len`, and `send()` refuses more.

What it needs in the system, both open for ESP-NOW only:
- `os/patches/linux/0002-…`: the kernel lets a Wi-Fi Direct device send Espressif's packets. The A733's kernel gets it from `os/board/a733/sources.sh`, the Pi 4's has a copy.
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

## Zero 3W: tried on 2026-12-31 with a P4 beside it

| `espnow_test` with a P4, Bluetooth pad connected | |
|---|---|
| No network joined | 2 of 200 lost at 32 bytes, 0 of 100 at 250 to 1100 bytes |
| Joined at 2.4 or 5 GHz (it moved between the two during the trial) | 6 to 14 % lost, there and back 20 to 40 ms on average |
| As fast as it goes, 250 bytes, joined | about 500 packets a second, 1 % not acknowledged |
| The largest packet | 1420 bytes; of 1440 and more none arrived. ESP-NOW allows 1470: `espnow_max` in the profile |
| Four minutes without a pause | no fall, no slower |

So a game must send again what matters, or use `set_only`. The pad and the network share the radio with it.

What went wrong first: the board started again 200 seconds after ESP-NOW was first used, in use or idle. The driver removes an unused Wi-Fi Direct device after 200 s, but never
noticed that it was in use, and did it in a timer, where it may not wait for the chip. `os/package/aic8800-sdio/after/espnow.patch` corrects both, and `os/board/a733/check.sh` looks for it.
The ROCK 2F's half of the driver does not wait there, so that board does not fall; but it too removes the device after 200 s of use. Not looked into: the next stay makes it again.

While ESP-NOW is busy the network connection may move or come again; the kernel then writes one harmless warning (`__cfg80211_roamed`).

How to see such a fall: `netconsole` over the cable, and a kprobe on `__schedule_bug` that prints the calls in one line. This kernel keeps nothing over a restart.

## Raspberry Pi 4: built in on 2026-12-31, not tried on a board

The board's own Wi-Fi and the firmware in our image (CYW43455, 7.45.265, FWID 01-b677b91b) can do it. Two others measured that on boards with the same chip:
[a Pi 3A+](https://github.com/chrmlinux/RPINOW/issues/1) (kernel 6.18.65, an ESP32-C6 beside it) and [two Pi 3B+](https://github.com/fughilli/splanc/pull/533) (kernel 6.12.87). RPINOW lists the Pi 4 as verified.

| Theirs, not ours | |
|---|---|
| Network on the same 2.4 GHz channel | sent to one 100 %, sent to all 90 to 94 % |
| Network at 5 GHz | about 42 % received: one radio goes to and fro. Our ROCK 2F loses 3 % |
| One send | about 50 ms in the driver as it was; about 3 ms with the wait taken out (measured on a Zero W) |
| Wi-Fi's power save on | 3 of 40 received: it must be off |
| Monitor mode | not in this firmware |

Only the host stopped it. `os/board/rpi4/patches/linux/`:
- `0003-cfg80211-…`: the same as `os/patches/linux/0002-…`, for this board's own kernel.
- `0004-brcmfmac-esp-now.patch`: Espressif's packets go out, once and without the 40 ms wait; "no acknowledgement" ends the wait (it was 2 s) and is no failure for a packet to all;
  the signal strength is passed on. While its setting `espnow` is 1, Wi-Fi's power save is off.

Different from the other boards: the driver writes our own address into every packet it receives, so **`broadcast` is always 0** for the app. A game that needs to know puts it into its data.
Space Karting HD does not look at it.

To do on the board, with a P4: `espnow_test ping|pong|flood`, on a 2.4 GHz and on a 5 GHz network. If 5 GHz is as bad as theirs, a game should use `set_only`.

Not taken: nexmon (changed firmware: monitor mode, but fragile and outside the radio's approval), a USB Wi-Fi stick or an ESP32 beside it (more to buy).

## Do not

- remove the Wi-Fi Direct device during a stay, or use monitor mode: either crashes this driver. `lx-espnow` leaves the device there.
- say that another board has ESP-NOW before it was tried.

## Tests

- `tests/host/espnow_brcm.c` (part of `tests/host/run.sh`): `lx-espnow` with a driver that behaves like the Pi 4's.
- `tests/espnow.py` (part of `tests/host/run.sh`): the rules, against a made-up radio; also the P4's own test app.
- `os/test/espnow.sh`: the finished image in an emulator, between two simulated radios.
- On the board, with a P4 beside it: `espnow_test ping|pong|flood`; numbers in `docs/FACTS_ROCK2F.md`.
