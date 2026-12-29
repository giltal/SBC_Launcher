SBC Launcher development card for boards with the Allwinner A733 (Orange Pi Zero 3W, Orange Pi 4 Pro). These files can be edited on a PC:

authorized_keys  SSH public keys that may log in as root, one per line. Without it SSH refuses everybody.
wifi.txt         ssid=<name>
                 password=<password>
                 country=<two letters, optional>
                 Read once; later in Settings -> Wi-Fi.
sbc.env          dtb=zero4.dtb           for an Orange Pi Zero 4 (its own first loader is needed too).
                 extraargs=mem=1G       makes a bigger board behave like a 1 GB one.
                 extraargs=sbc.shell    a login on HDMI in place of the launcher.
                 extraargs="mem=1G sbc.shell"    more than one: in quotes.

Ways in: Wi-Fi or a USB Ethernet adapter + SSH, the address is shown on HDMI; extraargs=sbc.shell, HDMI + USB keyboard;
serial console on the 40-pin header, pins 8 and 10, at 115200 baud. Local login: root, no password.
Apps, ROMs and saves are on the partition SBC, which the board makes on its first start. Flashing keeps it.
A setup opens by itself on the first start. It looks for a controller: hold its pairing button, or plug one in.
Boot logs are kept in /data/log on the board.
The firmware lies in front of the first partition and must stay there.
