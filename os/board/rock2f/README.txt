SBC Launcher development card for the Radxa ROCK 2F. These files can be edited on a PC:

authorized_keys  SSH public keys that may log in as root, one per line. Without it SSH refuses everybody.
wifi.txt         ssid=<name>
                 password=<password>
                 country=<two letters, optional>
                 Read once; later in Settings -> Wi-Fi.
sbc.env          extraargs=mem=1G   makes a bigger board behave like a 1 GB one.

                 extraargs=sbc.shell    a login on HDMI in place of the launcher.

Ways in: a USB Ethernet adapter + SSH, the address is shown on HDMI; extraargs=sbc.shell, HDMI + USB keyboard; USB-C cable to a PC (a serial port, and SSH to 10.55.0.1);
Wi-Fi + SSH; serial console on the 40-pin header at 1500000 baud. Local login: root, no password.
Apps, ROMs and saves are on the partition SBC, which the board makes on its first start. Flashing keeps it.
A setup opens by itself on the first start. It looks for a controller: hold its pairing button, or plug one in.
Boot logs are kept in /data/log on the board.
