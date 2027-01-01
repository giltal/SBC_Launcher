#!/usr/bin/env python3
"""Updates of the system, on an emulated board with a real U-Boot, our boot script and a card with everything of the image.

    slots-qemu.py <qemu-system-aarch64> <Image for QEMU> <u-boot.bin> <images dir> <host tools dir>

<u-boot.bin> may be "pifw" and <Image for QEMU> then "-": the Raspberry Pi 4's card, with its own kernel; pifw.py stands for the firmware, which starts what autoboot.txt says.
<u-boot.bin> may be a UEFI (.fd) and <Image for QEMU> then "-": the card of the A733 boards, with its own GRUB and kernel.

Each part has a card and a board of its own; they run side by side. Not a test of the board's own, older U-Boot.
SLOTS_OLD=<card image> adds a card of the A733 from before 2026-12-30, whose loader could not count."""
import base64, functools, http.server, os, re, shutil, socket, subprocess, sys, tempfile, threading, time
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "sdk", "tools"))
import firmware, pifw, store
from cryptography.hazmat.primitives import serialization
qemu, kernel, uboot, images, tools = sys.argv[1:6]; only = sys.argv[6:]; pi_board = only.pop(0) if only and only[0].startswith("rpi") else "rpi4"
env = dict(os.environ, PATH=tools + ":" + tools.replace("/bin", "/sbin") + ":" + os.environ["PATH"], MTOOLS_SKIP_CHECK="1")
tmp = tempfile.mkdtemp(dir=os.environ.get("SLOTS_TMP")); DTB = "rk3528-rock-2f.dtb"; lock = threading.Lock(); bad = []
uefi = uboot.endswith(".fd"); pi = uboot == "pifw"; board = "a733" if uefi else pi_board if pi else "rock2f"; tries = 1 if pi else 3; card = images + ("/sdcard-zero3w.img" if uefi else "/sdcard.img"); REC = 262144 + 2359296 if uefi else 0x7000
def sys_(x): return f"lx.slot={x}" if uefi or pi else f"starting system {x}"      # what is on the console when a system is started
def run(*w): return subprocess.run(w, check=True, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
MACHINE = [qemu, "-M", "virt,acpi=off" if uefi else "virt,virtualization=on", "-cpu", "cortex-a76" if uefi or pi and pi_board == "rpi5" else "cortex-a72" if pi else "cortex-a53", "-smp", "2", "-m", "1024", "-nographic"]
if not uefi and not pi: run(*MACHINE[:2], MACHINE[2] + f",dumpdtb={tmp}/{DTB}", *MACHINE[3:], "-bios", uboot)          # with -bios: that changes the machine

# -- the update server: a good system, and broken ones --
key = store.key_new(tmp + "/key.pem", "test"); store.key_new(tmp + "/other.pem", "test")
base = tmp + "/images"; os.mkdir(base); os.link(images + "/rootfs.squashfs", base + "/rootfs.squashfs") if os.stat(images).st_dev == os.stat(tmp).st_dev else shutil.copy(images + "/rootfs.squashfs", base)
if uefi or pi: shutil.copy(images + "/kernel.vfat", base)
else:
  with open(base + "/kernel.vfat", "wb") as f: f.truncate(48 << 20)
  run("mkfs.vfat", base + "/kernel.vfat"); run("mcopy", "-i", base + "/kernel.vfat", kernel, "::Image"); run("mcopy", "-i", base + "/kernel.vfat", f"{tmp}/{DTB}", "::" + DTB)
now = int(firmware.words(open(images + "/system.txt", "rb").read())["serial"])
def update(name, serial, sign="key", board=board, rootfs=None, **more):
    d = f"{tmp}/{name}.in"; os.mkdir(d); open(d + "/system.txt", "w").write(f"serial {serial}\nversion v-{name}\n")
    for f in ("kernel.vfat", "rootfs.squashfs"): os.symlink(rootfs if rootfs and f[0] == "r" else base + "/" + f, d + "/" + f)
    firmware.make(f"{tmp}/www/{name}", d, board, "For the test."); firmware.sign(f"{tmp}/www/{name}", f"{tmp}/{sign}.pem", "test")
os.mkdir(tmp + "/www"); garbage = tmp + "/garbage"; open(garbage, "wb").write(b"hsqs" + os.urandom(1 << 20))
tree = tmp + "/tree"; run("fakeroot", "sh", "-c", f"unsquashfs -d {tree} {base}/rootfs.squashfs && rm {tree}/usr/sbin/lx-core && sed -i 's/-lt 90/-lt 8/' {tree}/usr/bin/sbc-healthy && mksquashfs {tree} {tmp}/nolauncher -comp lz4")
update("good", now + 100); update("good2", now + 200); update("old", now - 100); update("other", now + 100, sign="other"); update("wrongboard", now + 100, board="other"); update("garbage", now + 100, rootfs=garbage); update("nolauncher", now + 100, rootfs=tmp + "/nolauncher")
shutil.copytree(tmp + "/www/good", tmp + "/www/bent"); f = next(p for p in os.listdir(tmp + "/www/bent") if p.endswith("squashfs")); h = open(f"{tmp}/www/bent/{f}", "r+b"); h.seek(9 << 20); b = h.read(1); h.seek(9 << 20); h.write(bytes([b[0] ^ 1])); h.close()
class Quiet(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *w): pass
web = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Quiet, directory=tmp + "/www")); threading.Thread(target=web.serve_forever, daemon=True).start()

class Board:
    def __init__(self, name):
        self.name = name; self.vars = f"{tmp}/{name}.vars"; uefi and shutil.copy(os.path.dirname(uboot) + "/edk2-arm-vars.fd", self.vars); self.img = f"{tmp}/{name}.img"; self.n = 0; run("cp", "--sparse=always", os.environ["SLOTS_OLD"] if name == "older" else card, self.img); os.truncate(self.img, 8 << 30)
        e = f"{tmp}/{name}.env"; open(e, "w").write('extraargs="console=ttyAMA0 loglevel=6"\ndtb=\n' if uefi else "extraargs=console=ttyAMA0 loglevel=6\n"); v = self.img + ("@@32M" if uefi else "@@16M")
        if pi: pass
        elif uefi: run("mcopy", "-o", "-i", v, e, "::sbc.env")
        else: run("mdel", "-i", v, "::Image"); run("mcopy", "-o", "-i", v, kernel, "::Image"); run("mcopy", "-o", "-i", v, f"{tmp}/{DTB}", "::" + DTB); run("mcopy", "-o", "-i", v, e, "::sbc.env")
        self.out = bytearray(); self.log = open(f"slots-{name}.log", "wb", 0); self.on()
    def on(self):
        if pi: return self.on_pi(False)
        self.q = subprocess.Popen([*MACHINE, "-monitor", "none", "-serial", "stdio", *(["-drive", f"if=pflash,unit=0,format=raw,readonly=on,file={uboot}", "-drive", f"if=pflash,unit=1,format=raw,file={self.vars}"] if uefi and self.name != "forgets" else ["-bios", uboot]), *(["-device", "nvme,drive=sd,serial=1,bootindex=0"] if uefi else ["-device", "sdhci-pci", "-device", "sd-card,drive=sd"]), "-drive", f"if=none,id=sd,format=raw,cache=unsafe,file={self.img}",
            "-device", "qemu-xhci", "-netdev", "user,id=net", "-device", "usb-net,netdev=net"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        def pump(q):
            while (b := q.stdout.read1(4096)): self.out.extend(b); self.log.write(b)
        threading.Thread(target=pump, args=(self.q,), daemon=True).start()
    def on_pi(self, once):                                            # the wish for a try is gone without power, and after one start
        os.makedirs(f"{tmp}/{self.name}.fw", exist_ok=True); self.part, k, line = pifw.start(self.img, f"{tmp}/{self.name}.fw", env, once); at = len(self.out); self.dead = False
        self.q = subprocess.Popen([*MACHINE, "-monitor", "none", "-serial", "stdio", "-no-reboot", "-kernel", k, "-append", line + " console=ttyAMA0 loglevel=6", "-device", "sdhci-pci", "-device", "sd-card,drive=sd", "-drive", f"if=none,id=sd,format=raw,cache=unsafe,file={self.img}",
            "-device", "qemu-xhci", "-netdev", "user,id=net", "-device", "usb-net,netdev=net"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        def pump(q):
            while (b := q.stdout.read1(4096)): self.out.extend(b); self.log.write(b)
            q.wait(); said = self.text(at)
            if not self.dead and "Power down" not in said[-300:]: self.on_pi("the next start is a try" in said)
        threading.Thread(target=pump, args=(self.q,), daemon=True).start()
    def cut(self): self.dead = True; self.q.kill(); self.q.wait(); time.sleep(0.3)      # the plug is pulled
    def text(self, at=0): return re.sub("(?m)^.*Unknown kernel command line.*$", "", self.out[at:].decode(errors="replace").replace("\r", ""))      # it repeats lx.slot
    def wait(self, pattern, secs, at=0):
        end = time.time() + secs
        while time.time() < end:
            if (m := re.search(pattern, self.text(at))): return m
            if self.q.poll() is not None and not pi: return None
            time.sleep(0.2)
    def login(self, at=0, secs=240):
        ok = self.wait(r"sbc-launcher login:", secs, at)
        if ok: k = len(self.out); self.q.stdin.write(b"root\n"); self.q.stdin.flush(); self.wait("# ", 20, k)
        return bool(ok)
    def sh(self, cmd, secs=60):
        self.n += 1; at = len(self.out); self.q.stdin.write(f"echo S''T{self.n}; {cmd}; echo E''N{self.n}\n".encode()); self.q.stdin.flush()
        m = self.wait(rf"(?s)ST{self.n}(?:\[[^\n]*)?\n(.*)EN{self.n}(?:\[[^\n]*)?\n", secs, at); return m[1] if m else "(no answer)"      # a message of the kernel may end up on the same line
    def until(self, cmd, pattern, secs):
        end = time.time() + secs
        while True:
            r = self.sh(cmd)
            if re.search(pattern, r) or time.time() > end: return r
            time.sleep(1)
    def reboot(self): at = len(self.out); self.q.stdin.write(b"reboot\n"); self.q.stdin.flush(); return at
    def known(self):                                                  # a UEFI: that its settings outlive a restart shows at the second start
        if uefi: at = self.reboot(); return self.login(at)
    def ready(self): self.until("ip addr; cat /run/sd.log", r"(?s)10\.0\.2\.15.*is ready|is ready.*10\.0\.2\.15", 90); self.sh("ps | grep -c x")
    def source(self, name, k=None): self.sh(f"printf 'board {board}\\nurl http://10.0.2.2:{web.server_port}/{name}/system.lxu\\nkey {k or key}\\nflag none\\n' > /data/update.conf")
    def install(self, name, secs=240): self.source(name); return self.sh("lx-update install 2>&1 | grep -v ^P", secs)
    def check(self, what, good, text=""):
        with lock:
            print(("PASS " if good else "FAIL ") + self.name + ": " + what, flush=True)
            if not good: bad.append(what); print("  | " + str(text).strip()[-1800:].replace("\n", "\n  | "))

def twice(b):                                                     # the whole life: a, b, a, and back
    b.check("as it was flashed: system a starts", b.login() and sys_("a") in b.text(), b.text()); b.ready()
    r = b.sh("lx-update status; lx-update trying || echo settled"); b.check("nothing is pending", "running a" in r and "trying none" in r and "settled" in r, r)
    b.sh("echo kept > /sd/saves/a.txt; echo kept > /data/b.txt; sync")
    if uefi: r = b.sh("lx-update status"); b.check("whether it could go back is not known at the first start", "known after a restart" in r, r); b.source("good"); r = b.sh("lx-update install"); b.check("so nothing is installed yet", "Restart the board once" in r, r); b.known(); b.ready(); r = b.sh("lx-update status"); b.check("at the second start it is", "count tries: yes" in r, r)
    b.source("good"); r = b.sh("lx-update check"); b.check("a newer system is offered", "O v-good\tFor the test." in r, r)
    for n, t in (("old", "\nN\n"), ("other", "not signed"), ("wrongboard", "another board"), ("nothing", "Try again later")): b.source(n); r = b.sh("lx-update check"); b.check(f"{n}: not offered", t in r and "\nO " not in r, r)
    r = b.install("old"); b.check("an older one is not installed", "not newer" in r, r)
    r = b.install("bent"); b.check("a damaged download is refused", "is damaged" in r, r); r = b.sh("lx-update status"); b.check("and nothing is pending after it", "trying none" in r, r)
    r = b.sh("sfdisk -d /dev/mmcblk0; sfdisk -V /dev/mmcblk0"); uefi or b.check("three places were made, the rest of the table is as before", all(x in r for x in ("p4 : start=     4194304", 'p5 : start=     1802240', 'name="system_b"', "No errors")) and "p8" not in r, r)
    r = b.install("good"); b.check("the new system is installed", "\nD\n" in r, r); r = b.sh("lx-update status; echo c > /sd/saves/c.txt"); b.check("it is to be tried", "trying b" in r and f"left {tries}" in r, r)
    at = b.reboot(); b.check("system b starts", b.login(at) and sys_("b") in b.text(at), b.text(at)); b.ready(); r = b.sh("cat /proc/cmdline; mount; lx-update status"); b.check("from its own partition, and it is on trial", ("dm-0" if uefi else "p6") in b.sh("ls -l /sys/dev/block/$(mountpoint -d /)") and f"tries left {tries - 1}" in r and "p3 on /data" in r, r)
    r = b.sh("cat /sd/saves/a.txt /data/b.txt /sd/saves/c.txt"); b.check("files on /sd and settings are kept", r.count("kept") == 2 and "c\n" in r, r)
    r = b.sh("lx-update back"); b.check("no new change while on trial", "still being checked" in r, r)
    r = b.until("lx-update status", "starts b trying none", 120); b.check("it proves itself", "starts b trying none" in r, r + b.sh("cat /run/healthy.log"))
    b.ready(); r = b.install("good2"); b.check("the next one goes to place a", "\nD\n" in r and "trying a" in b.sh("lx-update status"), r)
    at = b.reboot(); b.check("system a starts, with a kernel of its own", b.login(at) and sys_("a") in b.text(at) and "p2" in b.sh("ls -l /sys/dev/block/$(mountpoint -d /)"), b.text(at)); r = b.until("lx-update status", "starts a trying none", 150); b.check("it proves itself too", "starts a trying none" in r, r + b.sh("cat /run/healthy.log"))
    b.cut(); at = len(b.out); b.on(); b.check("after the plug was pulled it is still a", b.login(at) and "running a" in b.sh("lx-update status"), b.text(at))
    b.ready(); r = b.sh("lx-update back; lx-update status"); b.check("back: the system before is to be tried", "trying b" in r, r); at = b.reboot(); b.check("and starts", b.login(at) and "running b" in b.sh("lx-update status"), b.text(at))
def broken(b, name, secs):                                        # it does not start, or not well: three tries (or one), then the old one
    b.login(); b.known(); b.ready(); r = b.install(name); b.check("is installed", "\nD\n" in r, r); at = b.reboot()
    b.check(f"{tries} {'try' if pi else 'tries'}, then the old system is back", bool(b.wait(rf"(?s)({sys_('b')}.*){{{tries}}}{sys_('a')}", secs, at)) and b.login(b.text(at).rfind(sys_("a")) + at), b.text(at)); r = b.sh("lx-update status"); b.check("it says so", "running a" in r and "did not start" in r, r)
    b.ready(); b.source("good"); r = b.sh("lx-update check"); b.check("a repaired one can be had", "O v-good" in r and "did not start" in r, r)
    at = b.reboot(); b.check("no more tries later", b.login(at) and sys_("b") not in b.text(at), b.text(at))
def garbage_(b): broken(b, "garbage", 300)
def nolauncher(b): broken(b, "nolauncher", 500); b.ready(); r = b.sh("cat /data/log/update-failed.txt"); b.check("why is written down", "ends by itself" in r and "restarting" in r, r)
def forgets(b):                                                   # a UEFI whose settings end with the power: no update, and it starts all the same
    b.login(); b.cut(); at = len(b.out); b.on(); b.check("starts again", b.login(at), b.text(at)); b.ready(); r = b.install("good"); b.check("nothing is installed without a way back", "\nD\n" not in r and "Restart the board once" in r, r)
def older(b):                                                     # a card from before the firmware counted: gets the new loader over the network, then the new system
    os.mkdir(tmp + "/www/loader"); [shutil.copy(f, f"{tmp}/www/loader/{os.path.basename(f).lower()}") for f in (images + "/grub.cfg", images + "/lxcount.efi", images + "/efi-part/EFI/BOOT/bootaa64.efi", os.path.dirname(os.path.abspath(__file__)) + "/../board/a733/loader.sh", os.path.dirname(images) + "/target/usr/sbin/lx-update")]
    b.login(); b.ready(); b.sh("echo kept > /sd/saves/a.txt; mkdir /tmp/l; cd /tmp/l; for f in grub.cfg lxcount.efi bootaa64.efi loader.sh lx-update; do wget -q http://10.0.2.2:%d/loader/$f; done; chmod +x lx-update" % web.server_port)
    r = b.sh("sh loader.sh /tmp/l; ls /boot; mount | grep /boot; ./lx-update status"); b.check("gets the new loader", "is the new one" in r and "(ro" in r and "tries: no" in r, r); b.known(); b.known(); b.ready()
    b.sh("mkdir /tmp/l; cd /tmp/l; wget -q http://10.0.2.2:%d/loader/lx-update; chmod +x lx-update" % web.server_port); b.source("good"); r = b.sh("/tmp/l/lx-update status; /tmp/l/lx-update install | grep -v ^P", 240); b.check("then the new system", "tries: yes" in r and "\nD\n" in r, r)
    at = b.reboot(); b.check("which starts", b.login(at) and sys_("b") in b.text(at), b.text(at)); b.ready(); r = b.until("lx-update status", "starts b trying none", 120); b.check("and proves itself, with all files", "starts b trying none" in r and "kept" in b.sh("cat /sd/saves/a.txt"), r)
def cut(b):                                                       # the power goes at bad moments
    b.login(); b.known(); b.ready(); b.source("good"); b.q.stdin.write(b"lx-update install\n"); b.q.stdin.flush(); b.wait(r"\nP 3\d", 120); b.cut(); at = len(b.out); b.on()
    b.check("the plug was pulled while installing: the old system starts", b.login(at) and sys_("b") not in b.text(at) and "trying none" in b.sh("lx-update status"), b.text(at)); b.ready()
    r = b.install("good"); b.check("the next attempt works", "\nD\n" in r, r); b.sh("sync"); b.cut()
    with open(b.img, "r+b") as f: f.seek(REC * 512); f.write(os.urandom(512))          # half a write to the record
    at = len(b.out); b.on()
    if pi:                                                        # pulling the plug is no restart, so no try: that comes with the next one
        r = "" if not b.login(at) else b.sh("lx-update status"); b.check("a damaged record: its copy counts", "running a" in r and "trying b tries left 1" in r, r + b.text(at)); b.ready(); at = b.reboot(); b.login(at); r = b.until("lx-update status", "starts b trying none", 120); b.check("the new system starts and proves itself", "running b" in r and "starts b trying none" in r, r); b.sh("sync")
    else: b.check("a damaged record: its copy counts", b.login(at) and (uefi or "from its copy" in b.text(at)) and "running b" in b.sh("lx-update status"), b.text(at))
    b.cut()
    with open(b.img, "r+b") as f:
        for s in range(REC, REC + 9): f.seek(s * 512); f.write(os.urandom(512))
    at = len(b.out); b.on()
    if pi:                                                        # what starts is written in autoboot.txt, and that is still there
        b.check("both are gone: the firmware still knows", b.login(at) and "running b" in (r := b.sh("lx-update status")) and "starts b trying none" in r, b.text(at)); b.cut()
        run("mdel", "-i", b.img + "@@16M", "::autoboot.txt"); at = len(b.out); b.on(); b.check("autoboot.txt is gone: system a starts", b.login(at) and sys_("a") in b.text(at), b.text(at)); b.ready(); r = b.install("good2"); b.check("and nothing is installed", "autoboot.txt" in r and "\nD\n" not in r, r)
    else: b.check("both are gone: system a starts", b.login(at) and sys_("a") in b.text(at), b.text(at))

def first(b):                                                     # a card from before there were two systems: its boot script knows one
    b.login(); b.ready(); b.q.stdin.write(b"poweroff\n"); b.q.stdin.flush(); b.q.wait(60); v = b.img + "@@16M"; c = f"{tmp}/one.cmd"
    open(c, "w").write("""setenv env_addr ${pxefile_addr_r}
load ${devtype} ${devnum}:1 ${env_addr} sbc.env; env import -t -r ${env_addr} ${filesize}
part uuid ${devtype} ${devnum}:2 rootuuid
setenv bootargs "root=PARTUUID=${rootuuid} rootfstype=squashfs ro rootwait cgroup_enable=memory ${extraargs}"
load ${devtype} ${devnum}:1 ${kernel_addr_r} Image; load ${devtype} ${devnum}:1 ${fdt_addr_r} %s; booti ${kernel_addr_r} - ${fdt_addr_r}
""" % DTB); run("mkimage", "-C", "none", "-A", "arm64", "-T", "script", "-d", c, f"{tmp}/one.scr"); run("mcopy", "-o", "-i", v, f"{tmp}/one.scr", "::boot.scr"); at = len(b.out); b.on()
    b.check("the old boot script starts system a", b.login(at) and "starting system" not in b.text(at), b.text(at)); b.ready(); b.sh("echo kept > /sd/saves/a.txt")
    r = b.sh("lx-update back"); b.check("back is not possible yet", "no other system" in r, r); r = b.install("good"); b.check("the new system is installed", "\nD\n" in r, r)
    r = b.sh("ls /boot; mount | grep boot; cmp /boot/boot.scr /usr/share/lx/boot.scr && echo same"); b.check("the boot script is the new one, the old one is kept, partition 1 is read-only again", "boot.old" in r and "boot.new" not in r and "vfat (ro" in r and "same" in r, r)
    at = b.reboot(); b.check("the new system starts", b.login(at) and "starting system b" in b.text(at), b.text(at)); b.ready(); r = b.sh("cat /sd/saves/a.txt; lx-update status"); b.check("with everything that was on /sd", "kept" in r and "running b" in r, r)

def pi_only(b):                                                   # what only this kind of card has
    v = b.img + "@@16M"; f = f"{tmp}/user"; get = lambda n, w: (pifw.read(b.img, pifw.parts(b.img)[n], w, env) or b"").decode()
    b.login(); b.ready(); b.check("as flashed: from partition 1", b.part == 1); r = b.install("good"); b.check("is installed", "\nD\n" in r, r); at = b.reboot(); b.check("the try is from partition 7", b.login(at) and b.part == 7, b.text(at)); b.ready()
    t = subprocess.run(["sfdisk", "-d", b.img], env=env, stdout=subprocess.PIPE, encoding="utf-8").stdout; b.check("the new kernel partitions are of the kind a firmware looks at, without a letter in Windows", len(re.findall(r"EBD0A0A2-B9E5-4433-87C0-68B6B72699C7, .*kernel_[ab].*GUID:63", t)) == 2, t)
    at = len(b.out); b.cut(); b.on(); b.check("the plug is pulled during the try: the old one is back", b.login(at) and b.part == 1 and "did not start" in b.sh("lx-update status"), b.text(at)); b.ready()
    r = b.sh("lx-update back"); at = b.reboot(); b.check("a second try", b.login(at) and b.part == 7 and "\nD\n" in r, r + b.text(at)); r = b.until("lx-update status", "starts b trying none", 120); b.check("it proves itself", "starts b trying none" in r and "boot_partition=4\n[tryboot]\nboot_partition=1\n" in get(1, "autoboot.txt"), r + get(1, "autoboot.txt"))
    b.sh("sync"); b.cut(); open(f, "w").write("# mine\r\ncmdline=shell.txt\r\n"); run("mcopy", "-o", "-i", v, f, "::user.txt"); at = len(b.out); b.on(); b.login(at); b.ready(); r = b.until("cat /run/healthy.log", "has changed", 20); b.check("user.txt was changed on a PC: it is copied to the system that starts", "has changed" in r and "cmdline=shell.txt" in get(7, "user.txt"), r + get(7, "user.txt"))
    at = b.reboot(); b.check("and counts from then on", b.login(at) and "sbc.shell" in b.sh("cat /proc/cmdline") and b.part == 7, b.text(at)); b.ready()
    b.sh("sync"); b.cut(); open(f, "w").write("# mine again\r\n"); run("mcopy", "-o", "-i", v, f, "::user.txt"); b.on(); at = len(b.out); b.login(at); b.ready(); b.until("cat /run/healthy.log", "has changed", 20); at = b.reboot(); b.login(at); b.ready()      # with a login in place of the launcher no update can prove itself
    r = b.install("good2"); b.check("the next update takes it along", "\nD\n" in r and "# mine again" in get(5, "user.txt") and "lx.slot=a" in get(5, "cmdline.txt") and "mmcblk0p2 lx.slot=a" in get(5, "shell.txt"), r)
    at = b.reboot(); b.check("system a now has its kernel on partition 5", b.login(at) and b.part == 5 and sys_("a") in b.text(at), b.text(at)); r = b.until("lx-update status", "starts a trying none", 120); r += b.sh("touch /run/lx-poweroff; lx-update back; lx-update last; lx-update status"); b.check("shutting down is no try: it stays for the next restart", "trying b tries left 1" in r and "next start" not in r, r)
    b.sh("sync"); b.cut(); at = len(b.out); b.on(); b.login(at); r = b.sh("lx-update status"); b.check("after the power was off: still waiting", b.part == 5 and "trying b tries left 1" in r and "did not" not in r, r); b.ready(); at = b.reboot(); b.check("and tried then", b.login(at) and b.part == 7, b.text(at))

parts = {"first": first, "life": twice, "garbage": garbage_, "nolauncher": nolauncher, "cut": cut, "forgets": forgets, "older": older}
if "SLOTS_OLD" not in os.environ: del parts["older"]
if pi: parts["pi"] = pi_only
if uefi or pi: del parts["first"]
if not uefi: del parts["forgets"]                                        # there are no such cards
def one(n):
    b = None
    try: b = Board(n); parts[n](b)
    except Exception as x: bad.append(n); print("FAIL", n, repr(x), getattr(x, "output", ""), flush=True)
    finally:
        if b: b.dead = True; b.q.kill()
try:
    ts = [threading.Thread(target=one, args=(n,)) for n in parts if not only or n in only]; [t.start() for t in ts]; [t.join() for t in ts]
finally: web.shutdown(); shutil.rmtree(tmp)
print("console output: slots-*.log"); sys.exit(bool(bad))
