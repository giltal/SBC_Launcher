#!/usr/bin/env python3
"""Boots a copy of sdcard.img in QEMU and checks what our start-up scripts did.

    boot-qemu.py <qemu-system-aarch64> <Image for QEMU> <sdcard.img> [host tools dir]

Not a test of the board: other kernel options, no U-Boot, no GPU, no HDMI, no Wi-Fi."""
import os, re, shutil, socket, subprocess, sys, tempfile, threading, time

qemu, kernel, card = sys.argv[1:4]
tools = sys.argv[4] if len(sys.argv) > 4 else ""
env = dict(os.environ, PATH=tools + ":" + os.environ["PATH"], MTOOLS_SKIP_CHECK="1")
tmp = tempfile.mkdtemp()
img = os.path.join(tmp, "card.img")
shutil.copyfile(card, img)
size = 1 << (os.path.getsize(img) - 1).bit_length()          # QEMU wants a power of two
os.truncate(img, size)

# What a user would put on the boot partition (Windows line ends on purpose)
ident = os.path.join(tmp, "id")                              # a throwaway key pair
subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-C", "test", "-f", ident], check=True)
key = os.path.join(tmp, "authorized_keys")
open(key, "wb").write(open(ident + ".pub", "rb").read().strip() + b"\r\n")
subprocess.run(["mcopy", "-i", img + "@@16M", key, "::authorized_keys"], check=True, env=env)

with socket.socket() as s:                                    # a free port, led to the board's SSH
    s.bind(("127.0.0.1", 0)); port = s.getsockname()[1]

# virtualization=on: QEMU then answers the firmware calls of the Rockchip drivers with "not supported"
q = subprocess.Popen(
    [qemu, "-M", "virt,virtualization=on", "-cpu", "cortex-a53", "-smp", "4", "-m", "1024", "-nographic", "-monitor", f"unix:{tmp}/mon,server,nowait", "-serial", "stdio", "-no-reboot",
     "-kernel", kernel, "-append",
     "root=/dev/mmcblk0p2 rootfstype=squashfs ro rootwait console=ttyAMA0 loglevel=6 cgroup_enable=memory",
     "-device", "sdhci-pci", "-device", "sd-card,drive=sd", "-drive", f"if=none,id=sd,format=raw,file={img}",
     "-device", "qemu-xhci", "-netdev", f"user,id=net,hostfwd=tcp:127.0.0.1:{port}-:22"],
    stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
out = bytearray()
def pump():
    while (b := q.stdout.read1(4096)):
        out.extend(b)
threading.Thread(target=pump, daemon=True).start()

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
    q.stdin.write(f"{cmd}; echo E''ND{n}\n".encode()); q.stdin.flush()
    m = wait(rf"(?s)(.*)END{n}", secs, at)
    return m.group(1) if m else "(no answer)"

bad = 0
def check(name, good, text=""):
    global bad
    print(("PASS " if good else "FAIL ") + name)
    if not good:
        bad += 1
        print("  | " + text.strip()[-1500:].replace("\n", "\n  | "))

try:
    up = wait(r"sbc-launcher login:", 120)
    check("reaches a login", bool(up), out.decode(errors="replace"))
    if up:
        q.stdin.write(b"root\n"); q.stdin.flush()
        check("root logs in on the console", bool(wait(r"# ", 15, up.end())), out[-500:].decode(errors="replace"))
        r = sh("mount");                     check("boot, data and read-only root are mounted",
            all(re.search(p, r) for p in (r"on / type squashfs \(ro", r"p1 on /boot type vfat \(ro", r"p3 on /data type ext4 \(rw")), r)
        r = sh("cat /data/ssh/authorized_keys | od -c | tail -n 3; ls -ld /data/ssh /data/ssh/authorized_keys")
        check("SSH key is installed without \\r", "\\r" not in r and "-rw-------" in r and "drwx------" in r, r)
        r = sh("ps | grep -v grep");         check("dropbear runs", "dropbear" in r, r)
        r = sh("dbclient -y -y -o BatchMode=yes root@127.0.0.1 true < /dev/null 2>&1; ls /data/dropbear")
        check("SSH answers and refuses a login without a key", "_host_key" in r and "No auth methods" in r, r)
        r = sh("ip addr; cat /run/udhcpd-usb.conf; ls -l /dev/ttyGS0; ps | grep udhcpd")
        check("USB gadget: network address, DHCP and console", "10.55.0.1/24" in r and "ttyGS0" in r and "No such" not in r and "udhcpd /run" in r, r)
        # Plugged in only now, after the start-up scripts have run
        with socket.socket(socket.AF_UNIX) as s:
            s.connect(f"{tmp}/mon"); time.sleep(0.5); s.sendall(b"device_add usb-net,netdev=net,id=nic\n"); time.sleep(1)
        check("USB Ethernet: address after plugging in, and shown", bool(wait(r"sbc: \w+ has address 10\.0\.2\.15", 30)),
              sh("ip addr; dmesg | tail -n 20; ps | grep -e udhcpc -e sbc-"))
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
        q.stdin.write(b"poweroff\n"); q.stdin.flush()
        try: q.wait(30)
        except subprocess.TimeoutExpired: pass
        check("powers off cleanly", q.poll() is not None, out[-800:].decode(errors="replace"))
finally:
    if q.poll() is None: q.kill()
    open("qemu-boot.log", "wb").write(out)
    shutil.rmtree(tmp)
print("console output: qemu-boot.log")
sys.exit(bad != 0)
