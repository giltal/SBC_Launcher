#!/usr/bin/env python3
"""The SBC Imager (imager/, docs/IMAGER.md) on files that stand for cards. No real card is written to, and no administrator is needed.

    imager\\build.cmd test
    python tests/imager.py [-k word] [real image ...]        on Windows; with WSL also asks sfdisk and sgdisk about the tables

A real image is written over a card with games, once keeping them and once with the settings too."""
import concurrent.futures, gzip, hashlib, os, random, re, shutil, struct, subprocess, sys, tempfile, time, uuid, zipfile, zlib

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); exe = os.path.join(root, "build", "imager")
args = sys.argv[1:]; only = ""
if args[:1] == ["-k"]: only = args[1]; args = args[2:]
S = 512; MB = 2048; GAMES = 4194304                                   # sectors
tmp = tempfile.mkdtemp(prefix="imager"); wsl = shutil.which("wsl")
BASIC = uuid.UUID("EBD0A0A2-B9E5-4433-87C0-68B6B72699C7").bytes_le; LINUX = uuid.UUID("0FC63DAF-8483-4772-8E79-3D69D8477DE4").bytes_le

def noise(seed, n): return random.Random(seed).randbytes(n)
def exfat(size, label="SBC"):                                         # as much of one as anybody looks at: start sectors with their checksum, label
    b = bytearray(12 * S); b[0:11] = b"\xeb\x76\x90EXFAT   "; struct.pack_into("<QQIIIII", b, 64, 0, size, 2048, 64, 4096, (size - 4096) >> 6, 2); b[108] = 9; b[109] = 6
    for i in range(9): b[i * S + 510:i * S + 512] = b"\x55\xaa"
    s = 0
    for i, c in enumerate(b[:11 * S]):
        if i not in (106, 107, 112): s = ((s >> 1) | (s & 1) << 31) + c & 0xFFFFFFFF
    b[11 * S:] = struct.pack("<I", s) * 128; d = bytes([0x83, len(label)]) + label.encode("utf-16le")
    return bytes(b), d.ljust(32, b"\0")
def ext4(label): b = bytearray(4096); b[1080:1082] = b"\x53\xef"; b[1144:1144 + len(label)] = label.encode(); return bytes(b)
def fat(label): b = bytearray(512); b[54:62] = b"FAT16   "; b[43:54] = label.encode().ljust(11); b[510:] = b"\x55\xaa"; return bytes(b)

def mbr(parts, sig=0x5bc1a733):
    b = bytearray(S); struct.pack_into("<I", b, 440, sig); b[510:] = b"\x55\xaa"
    for n, t, start, size, *_ in parts: struct.pack_into("<BBBBBBBBII", b, 430 + 16 * n, 0x80 if n == 1 else 0, 0, 2, 0, t, 0, 3, 0, start, size)
    return bytes(b)
def gpt(parts, sectors):                                              # -> [(sector, bytes)]
    e = bytearray(128 * 128)
    for n, t, start, size, name in parts: e[128 * n - 128:128 * n] = t + uuid.uuid5(uuid.NAMESPACE_DNS, name + str(start)).bytes_le + struct.pack("<QQQ", start, start + size - 1, 0) + name.encode("utf-16le").ljust(72, b"\0")
    def head(me, other, at):
        h = bytearray(struct.pack("<8sIIIIQQQQ16sQIII", b"EFI PART", 0x10000, 92, 0, 0, me, other, 34, sectors - 34, b"D" * 16, at, 128, 128, zlib.crc32(e))); struct.pack_into("<I", h, 16, zlib.crc32(h)); return bytes(h).ljust(S, b"\0")
    m = bytearray(S); struct.pack_into("<BBBBBBBBII", m, 446, 0, 0, 2, 0, 0xEE, 255, 255, 255, 1, sectors - 1); m[510:] = b"\x55\xaa"; L = sectors - 1
    return [(0, bytes(m)), (1, head(1, L, 2)), (2, bytes(e)), (L - 32, bytes(e)), (L, head(L, 1, L - 32))]

def new(name, sectors, pieces):
    p = os.path.join(tmp, name); open(p, "wb").close()
    if os.name == "nt": subprocess.run(["fsutil", "sparse", "setflag", p], check=True, capture_output=True)      # else a hole of gigabytes is written out
    with open(p, "r+b") as f:
        f.seek(sectors * S - 1); f.write(b"\0")                          # not truncate(): on Windows it writes all the zeros
        for at, b in pieces: f.seek(at * S); f.write(b)
    return p
def get(p, sector, n=1):
    with open(p, "rb") as f: f.seek(sector * S); return f.read(n * S)

# The boards' own layouts, once as they are, for real images, and once with small partitions, which is quicker. The games are where they always are.
A_FULL = [(1, 0xEF, 32 * MB, 96 * MB), (2, 0x83, 128 * MB, 1153 * MB), (3, 0x83, 1281 * MB, 256 * MB)]
A733 = [(1, 0xEF, 32 * MB, 8 * MB), (2, 0x83, 40 * MB, 24 * MB), (3, 0x83, 64 * MB, 8 * MB)]; A_SET = 64 * MB; A_END = 72 * MB
ROCK = [(1, BASIC, 16 * MB, 8 * MB, "boot"), (2, LINUX, 24 * MB, 24 * MB, "system_a"), (3, LINUX, 48 * MB, 8 * MB, "data")]; R_END = 56 * MB
MORE = [(5, LINUX, R_END, 48 * MB, "kernel_a"), (6, LINUX, 928 * MB, 512 * MB, "system_b"), (7, LINUX, 1440 * MB, 48 * MB, "kernel_b")]
def body(parts, seed, v): return [(64, noise(seed, 64 * S))] * (seed != 0) + [(p[2] + 8 * i, noise(f"{v}{p[0]}{i}", 64 * S)) for p in parts for i in (1, 900)] + [(parts[0][2], fat("SBCBOOT")), (parts[1][2], b"hsqs" + noise(v, 508)), (parts[2][2], ext4("data"))]
def a733(name, v, fw=1): return new(name, A_END, [(0, mbr(A733))] + body(A733, fw and f"fw{v}", v))
def rock(name, v): return new(name, R_END + 40, gpt(ROCK, R_END + 40) + body(ROCK, f"ub{v}", v))
def games(size, start=GAMES): a, b = exfat(size); return [(start + 100, noise("rom0", 200 * S)), (start, a), (start + 4096, b), (start + size // 2, noise("rom1", 300 * S)), (start + size - 200, noise("rom2", 200 * S))]
CARD = 6144 * MB
def a733_card(name, entry=True, n=CARD, parts=A733): size = n - GAMES; return new(name, n, [(0, mbr(parts + [(4, 7, GAMES, size)] * entry))] + body(parts, "fwold", "old") + games(size)), size
def rock_card(name, updated=True, n=CARD):
    size = n - GAMES - 2048; parts = ROCK + [(4, BASIC, GAMES, size, "sd")] + MORE * updated
    return new(name, n, gpt(parts, n) + body(ROCK, "ubold", "old") + [(p[2], noise("old kernel", 3000 * S)) for p in MORE * updated] + [(0x7000, noise("slot", 512))] + games(size)), size

def run(*a, prog="imager-cli.exe"): r = subprocess.run([os.path.join(exe, prog), *map(str, a)], capture_output=True, text=True, timeout=600); return r.stdout + r.stderr
def kept(p, size, start=GAMES): return all(get(p, at, len(b) // S or 1)[:len(b)] == b for at, b in games(size, start))
def same(p, img, end, skip=()):                                       # the image is on the card, but for its table and what was kept
    with open(p, "rb") as f, open(img, "rb") as g:
        for at in range(0, end, MB):
            a, b = f.read(MB * S), g.read(MB * S)
            if at == 0: a, b = a[34 * S if get(img, 1)[:8] == b"EFI PART" else S:], b[34 * S if get(img, 1)[:8] == b"EFI PART" else S:]
            n = min(len(b), (end - at) * S)
            if a[:n] != b[:n] and not any(s <= at < e for s, e in skip): return False
    return True
def linux(p, tool):                                                    # what the board's own tools say about the table
    if not wsl: return ""
    q = "/mnt/" + p[0].lower() + p[2:].replace("\\", "/"); r = subprocess.run([wsl, "--", *tool.split(), q], capture_output=True); return (r.stdout + r.stderr).decode(errors="replace").replace("\0", "")
def sound(p, want):
    r = linux(p, "/usr/sbin/sfdisk -d")
    if not r: return True
    have = {(int(m[1]), int(m[2]), int(m[3])) for m in re.finditer(r"(\d+) : start= *(\d+), size= *(\d+)", r)}
    if have != {(x[0], x[2], x[3]) for x in want}: print(r); return False
    if "label: gpt" in r and "No problems found" not in (v := linux(p, "/usr/sbin/sgdisk -v")): print(v); return False
    return True

tests = []
def test(f): tests.append(f); return f

@test
def an_orange_pi_card_keeps_its_games(t):
    c, n = a733_card(t + "c"); i = a733(t + "i", "new"); r = run("write", "keep", i, c)
    yield "written", "done" in r, r
    yield "the games are untouched", kept(c, n), r
    yield "everything else is the image, settings too", same(c, i, A_END), r
    yield "the table has the image's three partitions and the games", get(c, 0) == mbr(A733 + [(4, 7, GAMES, n)]) and sound(c, A733 + [(4, 7, GAMES, n)]), r
@test
def settings_stay_when_asked(t):
    c, n = a733_card(t + "c"); i = a733(t + "i", "new"); old = get(c, A_SET, 8 * MB); r = run("write", "settings", i, c)
    yield "written, settings and games as before", "done" in r and get(c, A_SET, 8 * MB) == old and kept(c, n) and "KeepSettings" in r, r
    yield "the system is new", same(c, i, A_END, [(A_SET, A_END)]) and get(c, 40 * MB) == get(i, 40 * MB), r
@test
def a_rock_2f_card_that_was_updated(t):
    c, n = rock_card(t + "c"); i = rock(t + "i", "new"); want = ROCK + [(4, BASIC, GAMES, n, "sd")]; e = get(c, 2, 1)[384:512]; r = run("write", "keep", i, c)
    yield "written, games untouched", "done" in r and kept(c, n), r
    yield "the system is new, and the slot record is gone", same(c, i, R_END) and get(c, 0x7000) == bytes(512), r
    yield "the other system's places are gone, and an old kernel cannot start", r.count("Remove") == 3 and all(get(c, p[2], 2048) == bytes(MB * S) for p in MORE), r
    yield "the games' entry is the same to the bit", get(c, 2, 1)[384:512] == e, r
    yield "both tables are sound, the copy at the card's end", sound(c, want) and get(c, CARD - 1)[:8] == b"EFI PART" and get(c, 2, 32) == get(c, CARD - 33, 32), r
@test
def the_games_are_found_without_an_entry(t):                           # written with another imager, and not yet started
    c, n = a733_card(t + "c", entry=False); r = run("write", "keep", a733(t + "i", "new"), c)
    yield "put back", "done" in r and "put back" in r and kept(c, n) and sound(c, A733 + [(4, 7, GAMES, n)]), r
@test
def stopped_in_the_middle(t):
    c, n = a733_card(t + "c"); i = a733(t + "i", "new"); old = get(c, 0); r = run("write", "keep", i, c, 30)
    yield "the old table still names the games", "stopped" in r and get(c, 0) == old and kept(c, n), r
    r = run("write", "keep", i, c); yield "written again: all is well", "done" in r and kept(c, n) and same(c, i, A_END), r
@test
def erasing(t):
    c, n = a733_card(t + "c"); i = a733(t + "i", "new"); r = run("write", "erase", i, c)
    yield "written, and the board will not find the old games", "done" in r and same(c, i, A_END) and get(c, 0) == get(i, 0) and get(c, GAMES, 2048) == bytes(MB * S) and "Keep" not in r, r
    c, n = rock_card(t + "d"); i = rock(t + "j", "new"); r = run("write", "erase", i, c)
    yield "ROCK 2F: the same, the table's copy at the card's end", "done" in r and same(c, i, R_END) and get(c, GAMES, 2048) == bytes(MB * S) and sound(c, ROCK), r
    c = new(t + "e", CARD, []); r = run("write", "erase", a733(t + "k", "new"), c); yield "an empty card", "done" in r and sound(c, A733), r
@test
def another_kind_of_table(t):
    c, n = rock_card(t + "c"); i = a733(t + "i", "new"); r = run("write", "keep", i, c)
    yield "ROCK 2F card, Orange Pi image: games kept, no trace of the GPT", "done" in r and kept(c, n) and sound(c, A733 + [(4, 7, GAMES, n)]) and get(c, CARD - 1) == bytes(512), r
    c, n = a733_card(t + "d"); h = get(c, 0, 4096); r = run("write", "keep", rock(t + "j", "new"), c)
    yield "Orange Pi card, ROCK 2F image: refused, for the games fill the card to its end", "very end" in r and get(c, 0, 4096) == h and kept(c, n), r
@test
def refused_before_anything_is_written(t):
    def no(what, words, how, i, c):
        with open(c, "rb") as f: a = hashlib.sha256(f.read(256 << 20)).digest()
        r = run("write", how, i, c)
        with open(c, "rb") as f: return what, words in r and "refused" in r and "step" not in r and hashlib.sha256(f.read(256 << 20)).digest() == a, r
    i = a733(t + "i", "new"); c, n = a733_card(t + "c")
    big = new(t + "big", 2100 * MB, [(0, mbr([(1, 0xEF, 32 * MB, 96 * MB), (2, 0x83, 128 * MB, 1972 * MB)]))]); yield no("an image that reaches into the games", "would be damaged", "keep", big, c)
    cut = new(t + "cut", 60 * MB, [(0, mbr(A733))]); yield no("half an image", "not complete", "keep", cut, c)
    raw = new(t + "raw", 64 * MB, [(5, noise(1, 512))]); yield no("an image without a table", "no partition table", "keep", raw, c)
    yield no("a card with nothing to keep", "no partition behind", "keep", i, new(t + "e", CARD, []))
    yield no("a card that is too small", "too small", "erase", i, new(t + "s", 70 * MB, []))
    b = bytearray(mbr(A733)); struct.pack_into("<I", b, 446 + 16 + 8, 36 * MB); yield no("partitions that overlap", "nothing can be kept", "keep", i, new(t + "o", CARD, [(0, bytes(b))]))
    d, n = rock_card(t + "d")
    with open(d, "r+b") as f: f.seek(1024 + 40); f.write(b"\1"); f.seek((CARD - 33) * S + 40); f.write(b"\1")
    yield no("both copies of the table damaged", "nothing can be kept", "keep", i, d)
    e = new(t + "old", CARD, [(0, mbr([(1, 0xEF, 32 * MB, 96 * MB), (2, 0x83, 128 * MB, 512 * MB), (3, 0x83, 640 * MB, 8 * MB), (4, 7, GAMES, CARD - GAMES)])), (640 * MB, ext4("data"))] + games(CARD - GAMES))
    yield no("settings that lie elsewhere", "settings cannot be kept", "settings", i, e)
@test
def one_damaged_table_is_enough(t):
    c, n = rock_card(t + "c")
    with open(c, "r+b") as f: f.seek(512); f.write(bytes(512))
    r = run("write", "keep", rock(t + "i", "new"), c); yield "the copy at the card's end tells where the games are", "done" in r and kept(c, n) and sound(c, ROCK + [(4, BASIC, GAMES, n, "sd")]), r
@test
def packed_images(t):
    i = a733(t + "i.img", "new"); c, n = a733_card(t + "c")
    with open(i, "rb") as f, gzip.open(i + ".gz", "wb", 1) as g: shutil.copyfileobj(f, g, 1 << 22)
    r = run("write", "keep", i + ".gz", c); yield ".gz", "done" in r and kept(c, n) and same(c, i, A_END), r
    with zipfile.ZipFile(i + ".zip", "w", zipfile.ZIP_DEFLATED, compresslevel=1) as z: z.write(i, "x/card.img"); z.writestr("README.txt", "x")
    c, n = a733_card(t + "d"); r = run("write", "keep", i + ".zip", c); yield ".zip", "done" in r and kept(c, n) and same(c, i, A_END), r
    b = open(i + ".gz", "rb").read(); open(t_ := os.path.join(tmp, t + "bad.gz"), "wb").write(b[:len(b) // 2]); r = run("plan", "keep", t_, c); yield "half a .gz is refused", "refused" in r, r
    open(t_ := os.path.join(tmp, t + "a.img.xz"), "wb").write(b"x"); r = run("plan", "keep", t_, c); yield ".xz: asks to unpack it", "unpack" in r, r
@test
def warnings(t):
    c, n = a733_card(t + "c"); r = run("plan", "keep", a733(t + "i", "new", fw=0), c); yield "an image without firmware is named", "no firmware" in r, r
    r = run("plan", "keep", a733(t + "j", "new"), c); yield "one with it is not", "no firmware" not in r, r
def any_layout(t, part):                                                     # cards that are not ours: what lies behind the image stays, whatever it is
    R = random.Random(part); bad = ""; done = 0
    for k in range(10):
        g = R.random() < .5; end = R.randrange(40, 90); at = end + R.choice([0, 0, 1, 5]); n = 160; old = [(1, BASIC if g else 0x0C, 4 * MB, R.randrange(8, 30) * MB, "a")]; keep = []
        for j in R.sample([2, 3, 4], R.randrange(1, 4)):
            s = R.randrange(2, 20); keep.append((j, LINUX if g else 0x83, at * MB, s * MB, f"k{j}")); at += s + R.choice([0, 3])
        fill = [(p[2] + o, noise(f"{k}{p[0]}{o}", 8 * S)) for p in keep for o in (0, p[3] // 2, p[3] - 8)]; c = new(f"{t}c{k}", n * MB, (gpt(old + keep, n * MB) if g else [(0, mbr(old + keep, 1))]) + fill)
        ip = [(1, BASIC if g else 0x0C, 4 * MB, (end - 4) * MB, "n")]; i = new(f"{t}i{k}", end * MB + 40 * g, (gpt(ip, end * MB + 40) if g else [(0, mbr(ip, 2))]) + [(5 * MB, noise(k, 4096))])
        r = run("write", "keep", i, c); ok = "done" in r and all(get(c, a, len(b) // S) == b for a, b in fill) and same(c, i, end * MB) and (k % 5 or sound(c, ip + keep)); done += bool(ok)
        if not ok: bad += f"{k}: {r}\n"
        os.remove(c); os.remove(i)
    yield f"{done} of 10 made-up cards", done == 10, bad
def layouts(n):
    def f(t): return any_layout(t, n)
    f.__name__ = f"any_layout_{n}"; return f
tests += [layouts(n) for n in range(4)]
@test
def a_retroarch_pi_card(t):                                           # its games are inside an extended partition that fills the card, so they cannot stay
    c = new(t + "c", CARD, [(0, mbr([(1, 0x0C, 8192, 131072), (2, 0x83, 139264, 2097152), (3, 0x83, 2236416, 131072), (4, 0x0F, 2367488, CARD - 2367488)]))]); i = rock(t + "i", "new"); before = get(c, 0, 4096)
    r = run("write", "keep", i, c); yield "refused, nothing written", "refused" in r and get(c, 0, 4096) == before, r
    r = run("write", "games", i, c); size = (CARD - 34 - GAMES) // 2048 * 2048; yield "erased, with a place for the games", "done" in r and f"new 4 {GAMES} {size}" in r and sound(c, ROCK + [(4, BASIC, GAMES, size, "sd")]), r
    yield "that place is empty", get(c, GAMES, 2048) == bytes(MB * S), r

@test
def the_window(t):
    c, n = a733_card(t + "c"); i = a733(t + "i.img", "new"); shots = os.path.join(exe, "shots"); r = run(i, c, shots, prog="imager-ui-test.exe")
    for l in r.splitlines():
        if l[:4] in ("PASS", "FAIL"): yield l[13:] if l.startswith("PASS") else l[5:], l[:4] == "PASS", r
    yield "what it did is right", r.count("PASS") == 5 and kept(c, n) and same(c, i, A_END), r
def real(path):
    def f(t):
        g = get(path, 1)[:8] == b"EFI PART"; c, n = rock_card(t + "c") if g else a733_card(t + "c", parts=A_FULL); end = 880 * MB if g else os.path.getsize(path) // S
        r = run("write", "keep", path, c); yield "games kept, the rest is the image", "done" in r and kept(c, n) and same(c, path, end), r
        if not g:
            with open(c, "r+b") as f: f.seek((1281 * MB + 5000) * S); f.write(b"my settings".ljust(512))
            r = run("write", "settings", path, c); yield "again, with the settings", "done" in r and kept(c, n) and get(c, 1281 * MB + 5000)[:11] == b"my settings" and same(c, path, end, [(1281 * MB, 1537 * MB)]), r
    f.__name__ = "real_" + os.path.basename(path); return f
tests += [real(os.path.abspath(a)) for a in args]

def go(f):
    began = time.time()
    try: return [(f.__name__.replace("_", " ") + ": " + a, b, c) for a, b, c in f(f.__name__[:12] + str(tests.index(f)) + "_")]
    except Exception as e: import traceback; return [(f.__name__, False, traceback.format_exc())]
    finally: print(f"  ({f.__name__}: {time.time() - began:.0f} s)", file=sys.stderr, flush=True)
bad = 0
try:
    with concurrent.futures.ThreadPoolExecutor(8) as x:
        for l in x.map(go, [f for f in tests if only in f.__name__]):
            for name, ok, text in l:
                print(("PASS " if ok else "FAIL ") + name, flush=True)
                if not ok: bad += 1; print("  | " + text.strip().replace("\n", "\n  | "))
finally: shutil.rmtree(tmp, ignore_errors=True)
print(f"{bad} failed" if bad else "all passed"); sys.exit(bad != 0)
