# S6: ESP-NOW with the board's own Wi-Fi

Question: can the ROCK 2F's AIC8800 send and receive ESP-NOW, so that `PAPP_IF_ESPN` can work here? The way is that of
[RPINOW](https://github.com/chrmlinux/RPINOW) (MIT): packets go through a Wi-Fi Direct device, the chip's firmware stays as it is.

**Passed on the ROCK 2F with a P4 on 2026-12-29: 1400 of 1400 round trips, both ways, with Bluetooth on, also while joined to Wi-Fi.
Hears packets sent to all.** The numbers are in `docs/FACTS_ROCK2F.md`.

It is part of the system now (`docs/ESPNOW.md`): the two patches went to `os/`, the packets' format to `core/espnow_frame.h`, the test between two simulated
radios to `os/test/espnow.sh`, where `espnow_try` is the other side. `esp32_node/` makes an ESP32 the other side (ESP-IDF 5.5).

What went wrong on the way, and must not come back:
- The driver has not announced sending off the channel, so the kernel refuses packets with `OFFCHANNEL_TX_OK`; mac80211 refuses them without.
  The program tries both.
- A Wi-Fi Direct device removed during a stay crashes the driver's receiving thread: end the stay first, or leave the device there.
- Monitor mode crashes the driver (`rwnx_rxdataind_aicwf`), sometimes after a few packets. Not needed any more; do not use it on the board.
