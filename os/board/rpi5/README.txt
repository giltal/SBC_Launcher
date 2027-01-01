SBC Launcher development card for the Raspberry Pi 5. These files can be edited on a PC:

authorized_keys  SSH public keys that may log in as root, one per line. Without it SSH refuses everybody.
wifi.txt         ssid=<name>
                 password=<password>
                 country=<two letters, optional>
                 Read once; later in Settings -> Wi-Fi.
user.txt         Your own lines for the firmware's config.txt, at most 480 characters:
                 cmdline=shell.txt      a login on HDMI in place of the launcher.
                 total_mem=1024         makes a bigger board behave like a 1 GB one.
                 dtoverlay=disable-wifi-pi5 (or disable-bt-pi5)
                 usb_max_current_enable=1   more power for USB. Only with a 5 V, 5 A supply
                 dtoverlay=dwc2,dr_mode=peripheral    USB-C to a PC: a serial port, and SSH to 10.55.0.1
                 After a system update a change here counts from the second start on.
Leave the other files alone. autoboot.txt says which of the two systems starts.

Ways in: network cable or Wi-Fi + SSH, the address is shown on HDMI; cmdline=shell.txt, HDMI + USB keyboard;
serial console on the socket between the HDMI ones at 115200 baud. Local login: root, no password.
Apps, ROMs and saves are on the partition SBC, which the board makes on its first start. Flashing keeps it.
A setup opens by itself on the first start. It looks for a controller: hold its pairing button, or plug one in.
Boot logs are kept in /data/log on the board.
