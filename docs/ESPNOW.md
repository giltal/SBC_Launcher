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

## Do not

- remove the Wi-Fi Direct device during a stay, or use monitor mode: either crashes this driver. `lx-espnow` leaves the device there.
- say that another board has ESP-NOW before it was tried: the A733 boards use another half of the driver, which is not patched.

## Tests

- `tests/espnow.py` (part of `tests/host/run.sh`): the rules, against a made-up radio; also the P4's own test app.
- `os/test/espnow.sh`: the finished image in an emulator, between two simulated radios.
- On the board, with a P4 beside it: `espnow_test ping|pong|flood`; numbers in `docs/FACTS_ROCK2F.md`.
