#!/usr/bin/env python3
"""A card that a system has used, written again by the SBC Imager (docs/IMAGER.md), starts, with its games. In WSL, for the imager is a Windows program.

    imager-qemu.py <qemu-system-aarch64> <Image for QEMU, or a UEFI (.fd)> <first image> <image to write> <host tools dir> <imager-cli.exe>

Starts the first image on a new card, puts a file on /sd and one in /data, then writes the second image in two ways, side by side:
the games kept, and the games and settings kept."""
import os, re, shutil, subprocess, sys, tempfile, threading, time
from concurrent.futures import ThreadPoolExecutor

qemu, kernel, first, second, tools, cli = sys.argv[1:7]
uefi = kernel.endswith(".fd"); at = "@@32M" if uefi else "@@16M"; board = "A733" if uefi else "ROCK 2F"
env = dict(os.environ, PATH=tools + ":" + os.environ["PATH"], MTOOLS_SKIP_CHECK="1"); tmp = tempfile.mkdtemp(); bad = 0
def check(name, good, text=""):
    global bad
    print(("PASS " if good else "FAIL ") + f"{board}: {name}", flush=True)
    if not good: bad += 1; print("  | " + text.strip()[-2500:].replace("\n", "\n  | "))

class Board:
    def __init__(s, img):
        if uefi:                                              # QEMU's own device tree and console
            e = img + ".env"; open(e, "w").write('extraargs="console=ttyAMA0 loglevel=6"\ndtb=\n'); subprocess.run(["mcopy", "-o", "-i", img + at, e, "::sbc.env"], check=True, env=env)
        s.out = bytearray(); s.n = 0
        s.q = subprocess.Popen([qemu, "-M", "virt,acpi=off" if uefi else "virt,virtualization=on", "-cpu", "cortex-a76" if uefi else "cortex-a53", "-smp", "4", "-m", "1024", "-nographic", "-monitor", "none", "-serial", "stdio", "-no-reboot",
            *(["-bios", kernel, "-device", "nvme,drive=sd,serial=1,bootindex=0"] if uefi else ["-kernel", kernel, "-append", "root=/dev/mmcblk0p2 rootfstype=squashfs ro rootwait console=ttyAMA0 loglevel=6 cgroup_enable=memory",
            "-device", "sdhci-pci", "-device", "sd-card,drive=sd"]), "-drive", f"if=none,id=sd,format=raw,file={img}"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        threading.Thread(target=s.pump, daemon=True).start(); s.up = s.wait(r"sbc-launcher login:", 120)
        s.q.stdin.write(b"root\n"); s.q.stdin.flush(); s.wait(r"# ", 15, s.up.end() if s.up else 0); s.sd = s.until("cat /run/sd.log; mount", r"/sd is ready", 60)
    def pump(s):
        while (b := s.q.stdout.read1(4096)): s.out.extend(b)
    def wait(s, pattern, secs, start=0):
        end = time.time() + secs
        while time.time() < end and s.q.poll() is None:
            if m := re.search(pattern, s.out[start:].decode(errors="replace")): return m
            time.sleep(0.2)
    def sh(s, cmd):
        s.n += 1; a = len(s.out); s.q.stdin.write(f"echo S''TART{s.n}; {cmd}; echo E''ND{s.n}\n".encode()); s.q.stdin.flush()
        m = s.wait(rf"(?s)START{s.n}\r?\n(.*)END{s.n}", 30, a); return m[1].replace("\r", "") if m else "(no answer)"
    def until(s, cmd, pattern, secs):
        end = time.time() + secs
        while True:
            r = s.sh(cmd)
            if re.search(pattern, r) or time.time() > end: return r
            time.sleep(0.5)
    def off(s):
        s.q.stdin.write(b"poweroff\n"); s.q.stdin.flush()
        try: s.q.wait(40)
        except subprocess.TimeoutExpired: s.q.kill(); return False
        return True

def win(p): return subprocess.run(["wslpath", "-w", p], capture_output=True, text=True, check=True).stdout.strip()
def again(how):
    c = f"{tmp}/{how}.img"; subprocess.run(["cp", "--sparse=always", card, c], check=True)
    r = subprocess.run([cli, "write", how, win(second), win(c)], capture_output=True, text=True); r = r.stdout + r.stderr; check(f"{how}: the imager writes it", "done" in r, r)
    b = Board(c)
    try:
        r = b.sd + b.sh("md5sum -c /sd/saves/sum; cat /data/mine.txt; ls /data/sd-made"); check(f"{how}: starts, and the games are there", b.up and "rom.bin: OK" in r and "making exFAT" not in r and "corrupt" not in r, r + b.out[-800:].decode(errors="replace"))
        check(f"{how}: settings " + ("kept" if how == "settings" else "new"), ("still mine" in r) == (how == "settings"), r)
        r = b.sh("fsck.exfat -n $(readlink -f $(findmnt -n -o SOURCE /sd 2>/dev/null || mount | sed -n 's/ on .sd type.*//p')); D=$(mount | sed -n 's/p4 on .sd type.*//p'); sfdisk -V $D; sfdisk -d $D; cat /usr/share/lx/system.txt")
        check(f"{how}: the board finds nothing wrong with the card", "No errors detected" in r and "corrupt" not in r and re.search(r"p4 : start= *4194304", r), r); check(f"{how}: powers off", b.off())
    finally: b.q.poll() is None and b.q.kill()

try:
    card = f"{tmp}/card.img"; subprocess.run(["cp", "--sparse=always", first, card], check=True); os.truncate(card, 8 << 30); b = Board(card)
    try:
        r = b.sd + b.sh("cd /sd/saves; head -c 30000000 /dev/urandom > rom.bin; md5sum /sd/saves/rom.bin > sum; echo still mine > /data/mine.txt; sync; cat sum"); check("first start: the board makes /sd, a game is put there", "making exFAT" in r and "rom.bin" in r and b.off(), r)
    finally: b.q.poll() is None and b.q.kill()
    with ThreadPoolExecutor(2) as x: list(x.map(again, ["keep", "settings"]))
finally: shutil.rmtree(tmp)
sys.exit(bad != 0)
