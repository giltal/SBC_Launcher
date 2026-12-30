"""core/lxtryboot.h on file systems like those of the card: python3 tests/tryboot.py <tryboot_test>. Needs mkfs.vfat and mcopy (dosfstools, mtools)."""
import os, shutil, subprocess, sys, tempfile
prog = sys.argv[1]; env = dict(os.environ, PATH=os.environ["PATH"] + ":/sbin:/usr/sbin", MTOOLS_SKIP_CHECK="1")
subprocess.run([prog], check=True)
if not shutil.which("mkfs.vfat", path=env["PATH"]) or not shutil.which("mcopy", path=env["PATH"]): print("SKIP files of the firmware: no mkfs.vfat or mtools"); sys.exit()
with tempfile.TemporaryDirectory() as d:
    # FAT16 and FAT32 as genimage makes them (96 and 48 MB), large and small clusters, at the start of the file and at a place in it
    for bits, mb, spc, at in ((16, 96, 4, 0), (16, 48, 2, 16 << 20), (32, 96, 1, 16 << 20), (32, 48, 1, 0), (32, 700, 8, 0)):
        img = f"{d}/i"; open(img, "wb").truncate(at + (mb << 20)); run = lambda *w: subprocess.run(w, check=True, env=env, stdout=subprocess.DEVNULL)
        run("mkfs.vfat", "-F", str(bits), "-s", str(spc), "-n", "SBCBOOT", "--offset", str(at // 512), img, str(mb << 10))
        put = lambda name, data: (open(f"{d}/{name}", "wb").write(data), run("mcopy", "-o", "-i", f"{img}@@{at}", f"{d}/{name}", "::"))
        get = lambda n: subprocess.run([prog, img, str(at), n], stdout=subprocess.PIPE)
        want = b"# lx-slots-1 a=1\n".ljust(480, b"\n"); assert get("AUTOBOOTTXT").returncode == 1
        for i in range(150): put(f"a long name number {i}.txt", b"%d" % i)       # more than one cluster of the folder, so it goes on elsewhere
        put("Image.gz", os.urandom(3 << 20)); put("autoboot.txt", want); put("user.txt", b"first"); run("mdel", "-i", f"{img}@@{at}", "::user.txt"); put("user.txt", b"second" * 200)
        run("mmd", "-i", f"{img}@@{at}", "::shell.txt")
        assert get("AUTOBOOTTXT").stdout == want and get("USER    TXT").stdout == (b"second" * 200)[:512], (bits, mb, spc)
        assert get("SHELL   TXT").returncode == 1 and get("CMDLINE TXT").returncode == 1      # a folder; not there
    open(img, "wb").write(os.urandom(1 << 20)); assert get("AUTOBOOTTXT").returncode == 1
print("PASS the firmware's files: found in every kind of FAT, and rewritten in place")
