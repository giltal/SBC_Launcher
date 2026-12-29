# S6: ESP-NOW with the board's own Wi-Fi

Question: can the ROCK 2F's AIC8800 send and receive ESP-NOW, so that `PAPP_IF_ESPN` can work here? The way is that of
[RPINOW](https://github.com/chrmlinux/RPINOW) (MIT): packets go through a Wi-Fi Direct device, the chip's firmware stays as it is.

**Passed on the ROCK 2F with a P4 on 2026-12-29: 1400 of 1400 round trips, both ways, with Bluetooth on, also while joined to Wi-Fi.
Hears packets sent to all.** The numbers are in `docs/FACTS_ROCK2F.md`. Also works between two simulated radios (`build.sh test`).

What the sources say (AIC8800 driver d13d079, kernel 6.1.118):
- The driver sends any action frame from a Wi-Fi Direct device; the kernel's cfg80211 does not. `cfg80211.patch` opens it for ESP-NOW alone.
- The driver stays on a channel for 500 ms at most, so the program asks again and again. Between two stays packets can be missed.
- As it is, the driver does not get packets sent to all, and is deaf for 32 of every 85 ms. `aic8800.patch` changes two settings it gives the
  chip: the receive filter ("other networks") and `enable_nullcts` (keeping the air free for Bluetooth). The firmware stays as it is.

What went wrong on the way, and must not come back:
- The driver has not announced sending off the channel, so the kernel refuses packets with `OFFCHANNEL_TX_OK`; mac80211 refuses them without.
  The program tries both.
- A Wi-Fi Direct device removed during a stay crashes the driver's receiving thread: end the stay first, or leave the device there.
- Monitor mode crashes the driver (`rwnx_rxdataind_aicwf`), sometimes after a few packets. Not needed any more; do not use it on the board.

## On the board
Network cable in, an ESP32 or P4 near it on channel 1. All of it is in memory: a restart puts everything back.

1. `build.sh` in WSL; copy `cfg80211.ko`, `aic8800_fdrv.ko`, `espnow_try` and `board.sh` to `/tmp/espnow/` on the board.
2. The other side: `esp32_node/` on an ESP32 (ESP-IDF 5.5), or the P4 with `apps/espnow_test` of its own repo, over USB:
   `papp_dev.py run-ram espnow_test.papp info` (needs `present 1`), then `... pong 600 1`. If it says `joined 1`, the P4 is on
   a Wi-Fi network and uses that network's channel: give the same one to `board.sh` with `-c`. The P4 says nothing by itself,
   it only answers, so start with `ping`; `listen` needs `... say hello 20` on the P4.
3. `board.sh start`, then
   - `listen 20`: does it hear "node to all"? "node to you" comes only after we have sent something (`say hello 3`);
   - `ping 100 32`, `ping 50 1470`; with the node's address at the end if it does not find it;
   - `pong 9` here and `... flood 4 32 1` on the P4: shows when we hear nothing.
4. The same with the board on a Wi-Fi network: `sbc-wifi wlan0`.

Passed = hears packets to its own address and less than 5 % lost in `ping`. Hearing "to all" decides whether games between boards work as on the P4.
