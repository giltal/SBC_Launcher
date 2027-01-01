"""What a Raspberry Pi's firmware does before the kernel, for QEMU: reads autoboot.txt on the card's first partition and takes kernel and command line from the
partition it names. After Raspberry Pi's documentation of autoboot.txt and "tryboot"; NOT their firmware, and it does not prove what theirs does."""
import os, re, struct, subprocess
def parts(img):                                                  # GPT: number -> first byte
    with open(img, "rb") as f:
        f.seek(512); h = f.read(92); assert h[:8] == b"EFI PART"; at, n, size = struct.unpack("<QII", h[72:88]); f.seek(at * 512); t = f.read(n * size)
    return {i + 1: struct.unpack("<Q", t[i * size + 32:i * size + 40])[0] * 512 for i in range(n) if any(t[i * size:i * size + 16])}
def counted(img):                                                # boot_partition=N: the N-th of the kinds the firmware looks for FAT in, not partition N. Seen on a Pi 4
    kinds = {bytes.fromhex("a2a0d0ebe5b9334487c068b6b72699c7"), bytes.fromhex("28732ac11ff8d211ba4b00a0c93ec93b")}      # Microsoft basic data, EFI system
    with open(img, "rb") as f:
        f.seek(512); at, n, size = struct.unpack("<QII", f.read(92)[72:88]); f.seek(at * 512); t = f.read(n * size)
    return [i + 1 for i in range(n) if t[i * size:i * size + 16] in kinds]
def read(img, at, name, env):
    r = subprocess.run(["mtype", "-i", f"{img}@@{at}", "::" + name], env=env, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL); return r.stdout if r.returncode == 0 else None
def settings(text):                                              # config.txt with what it includes: the last one counts; sections other than [all] are left out
    out, on = {}, True
    for l in text.splitlines():
        l = l.strip()
        if l.startswith("["): on = l == "[all]"
        elif on and "=" in l and not l.startswith("#"): k, v = l.split("=", 1); out[k] = v
    return out
def start(img, work, env, once=False):
    """-> partition, file of the kernel, command line"""
    p = parts(img); auto = (read(img, p[1], "autoboot.txt", env) or b"").decode("ascii", "replace")[:512]; which = {"all": 1, "tryboot": None}; sec = "all"
    for l in auto.splitlines():
        if (m := re.match(r"\[(\w+)\]", l)): sec = m[1]
        elif (m := re.match(r"boot_partition=(\d+)$", l)) and sec in which: which[sec] = int(m[1])
    n = which["tryboot"] or which["all"] if once and "tryboot_a_b=1" in auto else which["all"]
    k = counted(img); n = k[n - 1] if 1 <= n <= len(k) else 1
    with open(img, "rb") as f:                                    # one of them without a first sector: it does not get past that. Seen on a Pi 4
        for i in k[:k.index(n)]:
            f.seek(p[i] + 510)
            if f.read(2) != b"\x55\xaa": n = 1; break
    PI5 = "bcm2712-rpi-5-b.dtb"                                  # a Pi 5 has its start4.elf on the board, and chooses the device tree itself
    if read(img, p[n], "start4.elf", env) is None and read(img, p[n], PI5, env) is None: n = 1                         # not a partition to start from
    conf = read(img, p[n], "config.txt", env).decode(); conf = re.sub(r"(?m)^include (\S+)$", lambda m: (read(img, p[n], m[1], env) or b"").decode(), conf); c = settings(conf)
    k = f"{work}/kernel"; data = read(img, p[n], c["kernel"], env); open(k, "wb").write(data); assert read(img, p[n], c.get("device_tree", PI5), env)
    return n, k, read(img, p[n], c.get("cmdline", "cmdline.txt"), env).decode().split("\n")[0].replace("console=ttyAMA10,115200 ", "")      # the Pi 5's serial port: QEMU has only ttyAMA0, and Linux gives up on all of that kind when one is not there
