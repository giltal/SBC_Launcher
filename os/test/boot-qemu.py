#!/usr/bin/env python3
"""Boots a copy of sdcard.img in QEMU and checks what our start-up scripts did.

    boot-qemu.py <qemu-system-aarch64> <Image for QEMU> <sdcard.img> [host tools dir]
    <Image for QEMU> may be a UEFI (.fd): then the card starts itself, with its own GRUB and kernel (A733 boards). Or "-": the card's own kernel, chosen as a Raspberry Pi's firmware does it (pifw.py)

First start: a new 8 GB card and an emulated screen. Second: the same card flashed again, no screen.
Not a test of the board: other kernel options, no U-Boot, no GPU, another display driver, no Wi-Fi."""
import base64, os, re, shutil, socket, subprocess, sys, tempfile, threading, time
import pifw

qemu, kernel, card = sys.argv[1:4]
uefi = kernel.endswith(".fd"); pi = kernel == "-"; disk = "nvme0n1" if uefi else "mmcblk0"; D = disk + "p"; at = "@@32M" if uefi else "@@16M"
tools = sys.argv[4] if len(sys.argv) > 4 else ""
env = dict(os.environ, PATH=tools + ":" + os.environ["PATH"], MTOOLS_SKIP_CHECK="1")
tmp = tempfile.mkdtemp()
img = os.path.join(tmp, "card.img")
shutil.copyfile(card, img)
os.truncate(img, 8 << 30)                                    # QEMU wants a power of two; the file is mostly holes

# What a user would put on the boot partition (Windows line ends on purpose)
ident = os.path.join(tmp, "id")                              # a throwaway key pair
subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-C", "test", "-f", ident], check=True)
key = os.path.join(tmp, "authorized_keys")
open(key, "wb").write(open(ident + ".pub", "rb").read().strip() + b"\r\n")
def add_key():
    subprocess.run(["mcopy", "-i", img + at, key, "::authorized_keys"], check=True, env=env)
    if uefi:                                                  # QEMU's own device tree and console
        e = os.path.join(tmp, "sbc.env"); open(e, "w").write('extraargs="console=ttyAMA0 loglevel=6"\ndtb=\n')
        subprocess.run(["mcopy", "-o", "-i", img + at, e, "::sbc.env"], check=True, env=env)
add_key()

with socket.socket() as s:                                    # a free port, led to the board's SSH
    s.bind(("127.0.0.1", 0)); port = s.getsockname()[1]

# virtualization=on: QEMU then answers the firmware calls of the Rockchip drivers with "not supported"
def start(*screen):
  global q, out, kernel, line
  if pi: _, kernel, line = pifw.start(img, tmp, env); line += " console=ttyAMA0 loglevel=6"
  out = bytearray()
  q = subprocess.Popen(
    [qemu, "-M", "virt,acpi=off" if uefi else "virt,virtualization=on", "-cpu", "cortex-a76" if uefi or "rpi5" in card else "cortex-a72" if pi else "cortex-a53", "-smp", "4", "-m", "1024", "-nographic", "-monitor", f"unix:{tmp}/mon,server,nowait", "-serial", "stdio", "-no-reboot",
     *(["-bios", kernel, "-device", "nvme,drive=sd,serial=1,bootindex=0"] if uefi else ["-kernel", kernel, "-append",
     line if pi else "root=/dev/mmcblk0p2 rootfstype=squashfs ro rootwait console=ttyAMA0 loglevel=6 cgroup_enable=memory",
     "-device", "sdhci-pci", "-device", "sd-card,drive=sd"]), "-drive", f"if=none,id=sd,format=raw,file={img}",
     "-device", "qemu-xhci", "-netdev", f"user,id=net,hostfwd=tcp:127.0.0.1:{port}-:22", *screen],
    stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
  def pump(q, out):
    while (b := q.stdout.read1(4096)):
        out.extend(b)
  threading.Thread(target=pump, args=(q, out), daemon=True).start()
def monitor(cmd):
    with socket.socket(socket.AF_UNIX) as s:
        s.connect(f"{tmp}/mon"); time.sleep(0.5); s.sendall(cmd.encode() + b"\n"); time.sleep(1)
def screen():                                                 # what the emulated screen shows: size, pixels
    monitor(f"screendump {tmp}/s.ppm")
    d = open(f"{tmp}/s.ppm", "rb").read(); m = re.match(rb"P6\s+(\d+) (\d+)\s+255\s", d)
    return int(m[1]), int(m[2]), d[m.end():]
def colours(p): return {p[i:i + 3] for i in range(0, len(p), 3)}
def off():
    q.stdin.write(b"poweroff\n"); q.stdin.flush()
    try: q.wait(30)
    except subprocess.TimeoutExpired: pass
    return q.poll() is not None
def until(cmd, pattern, secs):
    end = time.time() + secs
    while True:
        r = sh(cmd)
        if re.search(pattern, r) or time.time() > end: return r
        time.sleep(0.5)

def wait(pattern, secs, start=0):
    end = time.time() + secs
    while time.time() < end:
        m = re.search(pattern, out[start:].decode(errors="replace"))
        if m: return m
        if q.poll() is not None: break
        time.sleep(0.2)
    return None

n = 0
def sh(cmd, secs=30):
    global n
    n += 1
    at = len(out)
    q.stdin.write(f"echo S''TART{n}; {cmd}; echo E''ND{n}\n".encode()); q.stdin.flush()
    m = wait(rf"(?s)START{n}\r?\n(.*)END{n}", secs, at)          # not the command itself, which the console repeats
    return m.group(1).replace("\r", "") if m else "(no answer)"

bad = 0
def check(name, good, text=""):
    global bad
    print(("PASS " if good else "FAIL ") + name)
    if not good:
        bad += 1
        print("  | " + text.strip()[-1500:].replace("\n", "\n  | "))

try:
    start("-device", "virtio-gpu-pci,xres=1920,yres=1080")
    up = wait(r"sbc-launcher login:", 120)
    check("reaches a login", bool(up), out.decode(errors="replace"))
    if up:
        q.stdin.write(b"root\n"); q.stdin.flush()
        check("root logs in on the console", bool(wait(r"# ", 15, up.end())), out[-500:].decode(errors="replace"))
        r = until("mount", "on /data", 20);  check("boot, data and read-only root are mounted",
            all(re.search(p, r) for p in (r"on / type squashfs \(ro", D + r"1 on /boot type vfat \(ro", D + r"3 on /data type ext4 \(rw")), r)
        r = until("cat /run/sd.log; mount", r"/sd is ready", 60)
        check("a new card gets /sd: exFAT, the rest of the card", "making exFAT" in r and re.search(D + r"4 on /sd type exfat \(rw", r), r)
        r = sh(f"sfdisk -l /dev/{disk}; cat /sys/block/{disk}/{D}4/start /sys/block/{disk}/{D}4/size; df -m /sd")
        check("the partition table is sound and full", "4194304" in r and re.search(r"\n125[78]\d{4}\n", r) and "corrupt" not in r and "mismatch" not in r, r)
        if uefi:
            r = sh(f"lx-update good; lx-update status; lx-update install --unsigned /tmp/none; dd if=/dev/{disk} bs=512 skip=1 count=65535 2>/dev/null | tr -d '\\000' | wc -c")
            check("the updater knows the card with two places, and the firmware's place is never written to", "running a" in r and "count tries: known after a restart" in r and "Restart the board once" in r and re.search(r"(?m)^0$", r), r)
            r = sh("free -m; cat /proc/cmdline; uname -r;  ls /lib/modules/*/updates /lib/firmware/powervr; ls -l /lib/firmware/aic8800D80")
            print("  the kernel: " + r.strip().replace("\n", "\n  "))
        if pi:
            r = sh("lx-update good; lx-update last; lx-update user; lx-update status; free -m; uname -r; cat /proc/cmdline"); check("the updater knows the card and its autoboot.txt, and changes nothing", "running a" in r and "starts a trying none" in r and "\nF " not in r and "next start" not in r, r); print("  the kernel: " + r.strip().replace("\n", "\n  "))
            jpg = base64.b64encode(open(os.path.dirname(os.path.abspath(__file__)) + "/../../tests/covers/Super_Mario Bros (U).jpg", "rb").read()).decode()
            r = sh(f"echo {jpg} | base64 -d > /tmp/c.jpg; su -s /bin/sh nobody -c '/usr/libexec/lx-scan --cover /tmp/c 90 100' | wc -c"); check("a cover is read, without rights", re.search(r"(?m)^16012$", r), r)      # a head and 80 x 50 points
            r = sh("sleep 8; pidof lx-panel && echo waits; cat /run/panel.log /run/drivers.log; lsmod"); r += sh("mkdir -p /tmp/p; chmod 777 /tmp/p; su -s /bin/sh nobody -c '/usr/libexec/lx-panel --ppm /tmp/p/a < /dev/null; ls -l /tmp/p'"); check("without the status LCD nothing is wrong, and its page can be drawn", "waits" in r and "230415" in r and "panel_mipi_dbi" not in r and "rror" not in r, r)
        r = sh("ls -ld /sd/apps /sd/saves; su -s /bin/sh nobody -c 'id -u; echo kept > /sd/saves/a.txt && mkdir /sd/saves/d && echo written'; cat /sd/saves/a.txt")
        check("apps (user 65534) can write to /sd", "65534" in r and "written" in r and "kept" in r, r)
        r = until("dmesg | grep -e 'first picture' -e 'Run /sbin/init'; cat /run/lx-core.log; lx-ctl status", "first picture", 60)
        check("the launcher shows its picture", "first picture on the screen" in r and "app" in r, r)
        r = until("lx-ctl screen; cat /run/card.txt /data/setup.txt", "Hold the pairing button", 20); check("a new system begins with its setup, and looks for a controller", "Hold the pairing button" in r and "ready" in r and "step 0" in r, r)
        r = until("ls /sd/roms", "snes", 5); check("the setup made a folder for each system", "snes" in r and "quake" in r, r)
        def press(code): sh(f"lx-ctl input key {code} 1; lx-ctl input key {code} 0; sleep 0.5")
        press(40); r = until("lx-ctl screen", "Skip setup", 5); check("a keyboard can go on without one", "Skip setup" in r, r)
        press(80); press(40); r = sh("cat /data/setup.txt"); check("the setup can be skipped", "skipped" in r, r)
        r = until("lx-ctl screen", "No apps yet", 15); check("the home screen has read the card", "No apps yet" in r and "GB free" in r, r)
        sh("su -s /bin/sh nobody -c 'mkdir /sd/apps/demo; echo x > /sd/apps/demo/Demo.papp'"); r = until("lx-ctl screen", "> Demo", 10); check("an app copied to the card gets its tile", "> Demo" in r, r + sh("cat /run/lx-core.log"))
        w, h, p = screen(); top = p[:w * (h // 8) * 3]
        check("the home screen is on the screen", (w, h) == (1920, 1080) and all(bytes.fromhex(c) in colours(top) for c in ("3bc9f5", "3ddc84", "ffffff")), f"{w}x{h} {len(colours(p))} colours")
        r = sh("ps | grep -v grep | grep -e getty -e 'lx-'"); check("no login or cursor on the launcher's screen", "tty1" not in r and "lx-core" in r and "lx-devlink" in r, r)
        r = sh("P=$(pidof lx-core); kill -9 $P; sleep 3; N=$(pidof lx-core); echo was $P now $N; [ -n \"$N\" ] && [ $P != $N ] && echo restarted; lx-ctl status")
        check("the launcher comes back if it dies", "restarted" in r, r)
        r = sh("for i in $(seq 40); do lx-ctl status > /dev/null 2>&1 && break; sleep 0.5; done; touch /run/sbc-launch.off; lx-ctl quit; sleep 2; pidof lx-core || echo gone; rm /run/sbc-launch.off; sleep 3; pidof lx-core && echo back")
        check("sbc-launch.off holds it back", "gone" in r and "back" in r, r)
        r = sh("cat /data/devlink/pin; ls -l /data/devlink/pin; cat /run/home.txt; cat /run/devlink.log")
        check("DevLink has a PIN, and the home picture shows it", re.search(r"DevLink PIN \d{6}", r) and "-rw-------" in r, r)
        r = sh("cat /data/ssh/authorized_keys | od -c | tail -n 3; ls -ld /data/ssh /data/ssh/authorized_keys")
        check("SSH key is installed without \\r", "\\r" not in r and "-rw-------" in r and "drwx------" in r, r)
        r = sh("ps | grep -v grep");         check("dropbear runs", "dropbear" in r, r)
        r = sh("dbclient -y -y -o BatchMode=yes root@127.0.0.1 true < /dev/null 2>&1; ls /data/dropbear")
        check("SSH answers and refuses a login without a key", "_host_key" in r and "No auth methods" in r, r)
        r = sh("ip addr; cat /run/udhcpd-usb.conf; ls -l /dev/ttyGS0; ps | grep udhcpd")
        uefi or pi or check("USB gadget: network address, DHCP and console", "10.55.0.1/24" in r and "ttyGS0" in r and "No such" not in r and "udhcpd /run" in r, r)
        # Plugged in only now, after the start-up scripts have run
        _, _, before = screen()
        monitor("device_add usb-net,netdev=net,id=nic")
        check("USB Ethernet: address after plugging in, and shown", bool(wait(r"sbc: \w+ has address 10\.0\.2\.15", 30)),
              sh("ip addr; dmesg | tail -n 20; ps | grep -e udhcpc -e sbc-"))
        r = until("cat /run/home.txt", r"10\.0\.2\.15", 10); time.sleep(0.5)
        check("the address is on the home picture", "10.0.2.15" in r and screen()[2] != before, r)
        def ssh(*opt):
            return subprocess.run(["ssh", "-F", "none", "-p", str(port), "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                "-o", "BatchMode=yes", "-o", "ConnectTimeout=15", "-o", "IdentitiesOnly=yes", *opt, "root@127.0.0.1", "hostname"],
                capture_output=True, text=True, timeout=40)
        r = ssh("-i", ident);                check("SSH login with the key over USB Ethernet", r.stdout.strip() == "sbc-launcher", r.stdout + r.stderr)
        r = ssh("-i", "/dev/null");          check("SSH without the key is refused", r.returncode == 255 and "Permission denied" in r.stderr, r.stdout + r.stderr)
        r = sh("which modetest glmark2-es2-drm kmscube gdbserver strace evtest aplay wpa_supplicant")
        check("development tools are there", r.count("/usr/") >= 8, r)
        r = sh("cat /sys/fs/cgroup/cgroup.controllers; mkdir /sys/fs/cgroup/t; ls /sys/fs/cgroup/t; rmdir /sys/fs/cgroup/t")
        check("control groups v2: memory, freeze, kill", all(w in r for w in ("memory", "cgroup.freeze", "cgroup.kill")), r)
        r = sh("sleep 27; ls /data/log; grep -c . /data/log/boot-1.txt; grep userspace /data/log/boot-1.txt", 60)
        check("boot log is kept", "boot-1.txt" in r and "userspace ready" in r, r)
        check("powers off cleanly", off(), out[-800:].decode(errors="replace"))
        first = bytes(out)
        with open(card, "rb") as s, open(img, "r+b") as d: shutil.copyfileobj(s, d, 1 << 20)
        add_key(); start(); up = wait(r"sbc-launcher login:", 120)
        check("flashed again, without a screen: reaches a login", bool(up), out.decode(errors="replace"))
        q.stdin.write(b"root\n"); q.stdin.flush(); wait(r"# ", 15, up.end() if up else 0)
        r = until("cat /run/sd.log; cat /sd/saves/a.txt; mount", r"/sd is ready", 60)
        check("flashed again: the files on /sd are kept", "keeping the files" in r and "kept\n" in r and "making" not in r, r)
        r = sh("cat /run/card.txt; ls /data/setup.txt /data/launcher.conf"); check("flashed again: a new system, the setup is to come", "ready" in r and "done" not in r and r.count("No such file") >= 1, r)
        r = sh("sleep 5; ps | grep -v grep | grep -e devlink -e dropbear -e sbc-launch; grep -c 'no monitor' /run/lx-core.log; cat /run/lx-core.log; cat /proc/uptime")
        check("without a screen: DevLink and SSH run, the launcher keeps looking", "lx-devlink" in r and "dropbear" in r and "no monitor" in r and "tty1" not in r, r)
        r = until("lx-ctl quit; pidof sbc-services || echo services done", "services done", 40)
        check("the start-up scripts end", "services done" in r, r)
        check("powers off cleanly again", off(), out[-800:].decode(errors="replace"))
        out[:0] = first + b"\n==== second start ====\n"
finally:
    if q.poll() is None: q.kill()
    open("qemu-boot.log", "wb").write(out)
    shutil.rmtree(tmp)
print("console output: qemu-boot.log")
sys.exit(bad != 0)
