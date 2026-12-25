SBC Launcher development card for the Radxa ROCK 2F. These files can be edited on a PC:

authorized_keys  SSH public keys that may log in as root, one per line. Without it SSH refuses everybody.
wifi.txt         ssid=<name>
                 password=<password>
                 country=<two letters, optional>
sbc.env          extraargs=mem=1G   makes a bigger board behave like a 1 GB one.

Ways in: a USB Ethernet adapter + SSH, the address is shown on HDMI; HDMI + USB keyboard; USB-C cable to a PC (a serial port, and SSH to 10.55.0.1);
Wi-Fi + SSH; serial console on the 40-pin header at 1500000 baud. Local login: root, no password.
Boot logs are kept in /data/log on the board.
