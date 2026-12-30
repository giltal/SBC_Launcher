SBC Launcher development card for the Raspberry Pi 4 Model B. These files can be edited on a PC:

authorized_keys  SSH public keys that may log in as root, one per line. Without it SSH refuses everybody.
wifi.txt         ssid=<name>
                 password=<password>
                 country=<two letters, optional>
                 Read once; later in Settings -> Wi-Fi.
user.txt         Your own lines for the firmware's config.txt, at most 480 characters:
                 cmdline=shell.txt      a login on HDMI in place of the launcher.
                 total_mem=1024         makes a bigger board behave like a 1 GB one.
                 dtoverlay=disable-wifi (or disable-bt)
                 dtoverlay=dwc2,dr_mode=peripheral    USB-C to a PC: a serial port, and SSH to 10.55.0.1
                 After a system update a change here counts from the second start on.
Leave the other files alone. autoboot.txt says which of the two systems starts.

Ways in: network cable or Wi-Fi + SSH, the address is shown on HDMI; cmdline=shell.txt, HDMI + USB keyboard;
serial console on pins 8 and 10 at 115200 baud. Local login: root, no password. Use the HDMI socket beside USB-C.
Apps, ROMs and saves are on the partition SBC, which the board makes on its first start. Flashing keeps it.
A setup opens by itself on the first start. It looks for a controller: hold its pairing button, or plug one in.
Boot logs are kept in /data/log on the board.
start4.elf and fixup4.dat are Broadcom's: LICENCE.broadcom.
