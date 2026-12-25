#!/usr/bin/env python3
"""Works with an SBC Launcher over the network: sends apps, runs them, shows their log and the screen.
Same commands as the P4's papp_dev.py; needs nothing but Python.

  python sdk/tools/papp_dev.py deploy build/apps/hello/hello.papp [--timeout 30] [--inject 500:pad:A] [-- args...]
  python sdk/tools/papp_dev.py log | shot [screen.png] | frames | status | info | crash [--elf hello.elf]
  python sdk/tools/papp_dev.py run /sd/apps/hello/hello.papp [args...] | stop | reboot
  python sdk/tools/papp_dev.py ls /sd/apps | stat | mkdir | rm | mv | put local remote | get remote local
  python sdk/tools/papp_dev.py input pad A+START | key ENTER | text hello | mouse 20,-5,0,LEFT | state

The board: --host and --token, or the variables PAPP_HOST and PAPP_DEVLINK_TOKEN. The token is the six-digit PIN in
the board's /data/devlink/pin. Nothing is encrypted: use it on a network you trust.

deploy checks the app, copies it to /sd/apps/<name>/<name>.papp, runs it and shows its log until it ends. Its exit code
is the app's: 124 = it did not end in time and was stopped, 125 = no contact, 1 = also a crash.
"""
import argparse
import getpass
import io
import json
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import threading
import time
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import papp_check  # noqa: E402

SOF = b"\xA5\x44"
HDR = struct.Struct("<BBHI")                         # type, flags, seq, len
F_ERROR, F_APP = 1, 2
CHUNK = 16 * 1024
PING, INFO, TIME, AUTH, LS, STAT, MKDIR, RM, RENAME = 1, 2, 3, 4, 0x10, 0x11, 0x12, 0x13, 0x14
PUT_BEGIN, PUT_DATA, PUT_END, GET, RUN, STOP, STATUS = 0x20, 0x21, 0x22, 0x28, 0x30, 0x31, 0x32
REBOOT, CRASH, CRASH_CLEAR, SHOT, INPUT, LOG, EVENT = 0x40, 0x41, 0x42, 0x50, 0x51, 0x70, 0x71
INPUT_PAD, INPUT_KEY, INPUT_STATE, INPUT_MOUSE = 1, 2, 3, 7
SHOT_HDR = struct.Struct("<HHHHI")                   # width, height, format, rotation, total
SHOT_PNG = 2
MOUSE_BUTTONS = {"LEFT": 1, "RIGHT": 2, "MIDDLE": 4, "BACK": 8, "FORWARD": 16}
BUTTONS = {"A": 0, "B": 1, "X": 2, "Y": 3, "L1": 4, "R1": 5, "L2": 6, "R2": 7, "SELECT": 8, "START": 9, "L3": 10, "R3": 11,
           "HOME": 12, "MISC": 13, "UP": 16, "DOWN": 17, "LEFT": 18, "RIGHT": 19}
KEYS = {"ENTER": 0x28, "ESC": 0x29, "BACKSPACE": 0x2A, "TAB": 0x2B, "SPACE": 0x2C, "RIGHT": 0x4F, "LEFT": 0x50, "DOWN": 0x51,
        "UP": 0x52, **{f"F{i + 1}": 0x3A + i for i in range(12)}}
US_PLAIN = "abcdefghijklmnopqrstuvwxyz1234567890\r\x1b\b\t -=[]\\#;'`,./"
US_SHIFT = "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()\r\x1b\b\t _+{}|~:\"~<>?"


class DevLinkError(Exception):
    pass


class DevLink:
    """One connection. A thread sorts what arrives: answers by their number, log lines and events to callbacks."""

    def __init__(self, host, token, port=3234, on_log=None, on_event=None):
        self.on_log = on_log or (lambda app, text: None)
        self.on_event = on_event or (lambda ev: None)
        self.seq, self.answers, self.alive = 0, {}, True
        self.lock, self.cond = threading.Lock(), threading.Condition()
        if not re.fullmatch(r"[0-9]{6}", token or ""):
            raise DevLinkError("the PIN has six digits: it is in the board's /data/devlink/pin")
        try:
            self.sock = socket.create_connection((host, port), timeout=5)
        except OSError as e:
            raise DevLinkError(f"no contact with {host}:{port}: {e}") from e
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.sock.settimeout(None)
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.reader.start()
        try:
            self.request(AUTH, token.encode())
        except DevLinkError:
            self.close()
            raise

    def close(self):
        self.alive = False
        try:
            self.sock.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        self.reader.join(timeout=1)
        self.sock.close()

    def _read(self):
        f = self.sock.makefile("rb")
        try:
            while True:
                head = f.read(2 + HDR.size)
                if len(head) < 2 + HDR.size or head[:2] != SOF:
                    break
                typ, flags, seq, n = HDR.unpack_from(head, 2)
                body = f.read(n + 4)
                if len(body) < n + 4 or zlib.crc32(head[2:] + body[:n]) != struct.unpack_from("<I", body, n)[0]:
                    break
                body = body[:n]
                if typ == LOG:
                    self.on_log(bool(flags & F_APP), body.decode("utf-8", "replace"))
                elif typ == EVENT:
                    self.on_event(json.loads(body.decode("utf-8", "replace")))
                else:
                    with self.cond:
                        self.answers[seq] = (flags, body)
                        self.cond.notify_all()
        except (OSError, ValueError):
            pass
        with self.cond:
            self.alive = False
            self.cond.notify_all()

    def request(self, typ, payload=b"", timeout=15.0):
        with self.lock:
            self.seq = seq = self.seq % 0xFFFF + 1
            body = HDR.pack(typ, 0, seq, len(payload)) + payload
            try:
                self.sock.sendall(SOF + body + struct.pack("<I", zlib.crc32(body)))
            except OSError as e:
                raise DevLinkError(f"the connection was closed: {e}") from e
        with self.cond:
            if not self.cond.wait_for(lambda: seq in self.answers or not self.alive, timeout):
                raise DevLinkError("the board does not answer")
            if seq not in self.answers:
                raise DevLinkError("the board closed the connection (after wrong PINs it accepts nobody for a while)")
            flags, body = self.answers.pop(seq)
        if flags & F_ERROR:
            raise DevLinkError(body.decode("utf-8", "replace"))
        return body

    def json(self, typ, payload=b""):
        return json.loads(self.request(typ, payload).decode("utf-8", "replace"))

    def ls(self, path):
        """-> entries, True if there were more than fit"""
        raw = self.request(LS, path.encode()).decode("utf-8", "replace")
        return json.loads(raw.split("\n#")[0]), raw.endswith("\n#truncated")

    def put_bytes(self, data, remote, progress=False):
        t0 = time.time()
        self.request(PUT_BEGIN, struct.pack("<II", len(data), zlib.crc32(data)) + remote.encode() + b"\0")
        for off in range(0, len(data), CHUNK):
            self.request(PUT_DATA, data[off:off + CHUNK])
            if progress and sys.stderr.isatty():
                print(f"\r  {remote}: {min(100, (off + CHUNK) * 100 // len(data)):3d}%", end="", file=sys.stderr, flush=True)
        self.request(PUT_END, timeout=60)
        dt = max(time.time() - t0, 1e-3)
        if progress:
            print(f"{chr(13) if sys.stderr.isatty() else ''}  {remote}: {len(data):,} bytes in {dt:.1f} s ({len(data) / dt / 1024:,.0f} KB/s)", file=sys.stderr)

    def put(self, local, remote, progress=True):
        with open(local, "rb") as f:
            self.put_bytes(f.read(), remote, progress)

    def get(self, remote):
        out = bytearray()
        while True:
            r = self.request(GET, struct.pack("<II", len(out), CHUNK) + remote.encode() + b"\0", timeout=60)
            out += r[4:]
            if len(r) <= 4 or len(out) >= struct.unpack_from("<I", r)[0]:
                return bytes(out)

    def shot(self):
        """-> width, height, PNG"""
        out = bytearray()
        while True:
            r = self.request(SHOT, struct.pack("<II", len(out), CHUNK))
            w, h, fmt, _, total = SHOT_HDR.unpack_from(r)
            if fmt != SHOT_PNG:
                raise DevLinkError(f"unknown picture format {fmt}: is this a P4? Use its own papp_dev.py")
            out += r[SHOT_HDR.size:]
            if len(out) >= total:
                return w, h, bytes(out)
            if len(r) <= SHOT_HDR.size:
                raise DevLinkError("the picture is incomplete")

    def run(self, path, args=()):
        self.request(RUN, b"".join(a.encode() + b"\0" for a in [path, *args]))

    def stop(self, grace=2000):
        self.request(STOP, struct.pack("<I", grace))


def smaller_png(png):
    """The board sends its picture uncompressed: it has better things to do."""
    out, at = io.BytesIO(png[:8]), 8
    out.seek(8)
    while at < len(png):
        n, tag = struct.unpack_from(">I4s", png, at)
        body = png[at + 8:at + 8 + n]
        if tag == b"IDAT":
            body = zlib.compress(zlib.decompress(body), 6)
        out.write(struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body)))
        at += 12 + n
    return out.getvalue()


# -- input --

def key_usage(name):
    """-> (usage, modifiers) for a key name, one character or a hex usage"""
    if name.upper() in KEYS:
        return KEYS[name.upper()], 0
    if len(name) == 1:
        for table, mods in ((US_PLAIN, 0), (US_SHIFT, 2)):
            for i, c in enumerate(table):
                if c == name and i != 0x32 - 4:      # not the '#' key that US keyboards lack
                    return 4 + i, mods
    try:
        return int(name, 16), 0
    except ValueError:
        raise DevLinkError(f"unknown key {name}; one of {', '.join(KEYS)}, a character or a HID usage like 0x28") from None


def names_mask(spec, names):
    mask = 0
    for n in filter(None, spec.upper().replace(",", "+").split("+")):
        if n not in names:
            raise DevLinkError(f"unknown button {n}; one of {', '.join(names)}")
        mask |= 1 << names[n] if names is BUTTONS else names[n]
    return mask


def send_input(dl, what, value, player=0, hold=100):
    if what == "pad":
        dl.request(INPUT, struct.pack("<BBII", INPUT_PAD, player, names_mask(value, BUTTONS), hold))
    elif what == "key":
        dl.request(INPUT, struct.pack("<BHHI", INPUT_KEY, *key_usage(value), hold))
    elif what == "text":
        for ch in value.replace("\\n", "\r"):
            dl.request(INPUT, struct.pack("<BHHI", INPUT_KEY, *key_usage(ch), 30))
            time.sleep(0.06)
    elif what == "mouse":                            # dx,dy[,wheel][,LEFT+RIGHT]
        num = [int(x) for x in value.split(",") if re.fullmatch(r"\s*[-+]?\d+\s*", x)]
        names = [x for x in value.split(",") if not re.fullmatch(r"\s*[-+]?\d+\s*", x)]
        dx, dy, wheel = (num + [0, 0, 0])[:3]
        dl.request(INPUT, struct.pack("<BhhbBI", INPUT_MOUSE, dx, dy, wheel, names_mask("+".join(names), MOUSE_BUTTONS), hold))
    else:
        raise DevLinkError(f"unknown kind of input {what}")


def run_injections(dl, specs, done):
    """specs: MS:KIND:VALUE, MS after the start"""
    t0 = time.time()
    for spec in sorted(specs, key=lambda s: int(s.split(":")[0])):
        ms, what, value = spec.split(":", 2)
        if done.wait(max(0, t0 + int(ms) / 1000 - time.time())):
            return
        try:
            send_input(dl, what, value)
            print(f"[inject] {what} {value}", file=sys.stderr)
        except DevLinkError as e:
            print(f"[inject] {spec}: {e}", file=sys.stderr)


# -- crashes --

def functions(elf):
    """[(address, size, name)] from an ELF file that was not stripped"""
    with open(elf, "rb") as f:
        d = f.read()
    if d[:5] != b"\x7fELF\x02":
        raise DevLinkError(f"{elf} is not a 64-bit ELF file")
    shoff, shnum = struct.unpack_from("<Q", d, 40)[0], struct.unpack_from("<H", d, 60)[0]
    sh = [struct.unpack_from("<IIQQQQIIQQ", d, shoff + i * 64) for i in range(shnum)]
    out = []
    for s in sh:
        if s[1] == 2:                                # SYMTAB
            strs = sh[s[6]][4]
            for o in range(s[4], s[4] + s[5], 24):
                name, info, _, shndx, value, size = struct.unpack_from("<IBBHQQ", d, o)
                if info & 15 == 2 and shndx:
                    out.append((value, size, d[strs + name:d.index(b"\0", strs + name)].decode()))
    return sorted(out)


def symbolize(elf, offsets):
    """offsets in the app -> "function +0x10", with file and line if addr2line or llvm-symbolizer is installed"""
    fn, out = functions(elf), []
    for o in offsets:
        hit = [f for f in fn if f[0] <= o < f[0] + max(f[1], 1)]
        out.append(f"{hit[-1][2]} +{o - hit[-1][0]:#x}" if hit else "?")
    tool = shutil.which("llvm-symbolizer") or shutil.which("aarch64-linux-gnu-addr2line")
    if tool and offsets:
        opt = ["--obj=" + elf, "-s", "--output-style=GNU"] if "llvm" in tool else ["-s", "-e", elf]
        lines = subprocess.run([tool] + opt + ([] if "llvm" not in tool else ["--functions=none"]) + [hex(o) for o in offsets],
                               capture_output=True, text=True).stdout.split("\n")
        out = [f"{a}  {b}" if b and not b.startswith("??") else a for a, b in zip(out, lines + [""] * len(out))]
    return out


def print_crash(text, elf=None):
    if not text:
        print("no crash since the launcher started (older ones: /sd/crash_reports)")
        return
    app = os.path.splitext(os.path.basename(text.split("\n")[0]))[0]
    if not elf:
        guess = os.path.join(os.path.dirname(os.path.dirname(HERE)), "build", "apps", app, app + ".elf")
        elf = guess if os.path.isfile(guess) else None
    pat = re.compile(r"/" + re.escape(app) + r"\.papp \+ (0x[0-9a-f]+)")
    lines = text.rstrip("\n").split("\n")
    found = [int(m[1], 16) for m in map(pat.search, lines) if m]
    names = iter(symbolize(elf, found) if elf else [])
    for line in lines:
        print(line + (f"   {next(names)}" if elf and pat.search(line) else ""))
    if found and not elf:
        print("(give its .elf with --elf to see the functions)")


# -- commands --

def print_log(app, text):
    sys.stdout.write(("[app] " if app else "") + text + ("" if text.endswith("\n") else "\n"))
    sys.stdout.flush()


def check_app(dl, path):
    arch = dl.json(INFO).get("arch", "arm64")
    if not papp_check.report(path, arch, quiet=True, out=sys.stderr):
        raise DevLinkError("not sent: it would not run on this board")


def app_remote_path(dl, name):
    """An app that was moved into a folder of the home screen stays there."""
    try:
        top = [e["n"] for e in dl.ls("/sd/apps")[0] if e["d"]]
        if name not in top:
            for folder in top:
                if any(e["d"] and e["n"] == name for e in dl.ls(f"/sd/apps/{folder}")[0]):
                    return f"/sd/apps/{folder}/{name}/{name}.papp"
    except DevLinkError:
        pass                                         # no /sd/apps yet: put makes it
    return f"/sd/apps/{name}/{name}.papp"


def stop_and_wait(dl):
    s = dl.json(STATUS)
    if s["state"] == "idle":
        return
    print(f"stopping {s['app']}", file=sys.stderr)
    dl.stop(1000)
    end = time.time() + 5
    while dl.json(STATUS)["state"] != "idle":
        if time.time() > end:
            raise DevLinkError("the running app does not go away")
        time.sleep(0.05)


def cmd_deploy(dl, a):
    for s in a.inject:
        if not re.fullmatch(r"\d+:(pad|key|text|mouse):.*", s, re.S):
            raise DevLinkError(f"--inject {s}: expected MS:pad|key|text|mouse:VALUE")
    name = os.path.splitext(os.path.basename(a.file))[0]
    check_app(dl, a.file)
    remote = a.dest or app_remote_path(dl, name)
    stop_and_wait(dl)
    dl.put(a.file, remote)
    icon = os.path.join(os.path.dirname(os.path.abspath(a.file)), "icon.png")
    if os.path.isfile(icon):
        dl.put(icon, remote.rsplit("/", 1)[0] + "/icon.png")

    done, box = threading.Event(), []

    def on_event(ev):
        if ev.get("ev") == "app_exit":
            box.append(ev)
            done.set()
    dl.on_event = on_event
    print(f"running {remote}", file=sys.stderr)
    dl.run(remote, a.args)
    if a.inject:
        threading.Thread(target=run_injections, args=(dl, a.inject, done), daemon=True).start()
    end = time.time() + a.timeout if a.timeout else None
    while not done.wait(0.5):
        if not dl.alive:
            raise DevLinkError("the connection was lost while the app ran")
        if end and time.time() > end:
            print(f"still running after {a.timeout:g} s: stopping it", file=sys.stderr)
            dl.stop(1000)
            done.wait(5)
            return 124
    ev = box[0]
    print(f"app ended: code {ev['code']}" + (f", signal {ev['signal']}" if ev.get("signal") else "") + (", forced" if ev["forced"] else "") +
          (", out of memory" if ev.get("oom") else "") + f", {ev.get('frames', 0)} frames in {ev.get('ms', 0) / 1000:.1f} s" +
          (f": {ev['why']}" if ev.get("why") else ""), file=sys.stderr)
    if ev.get("signal"):
        elf = os.path.splitext(a.file)[0] + ".elf"
        print_crash(dl.json(CRASH)["text"], elf if os.path.isfile(elf) else None)
        return 1
    return ev["code"] if 0 <= ev["code"] < 124 else 1


def cmd_frames(dl, seconds):
    a = dl.json(STATUS)
    time.sleep(seconds)
    b = dl.json(STATUS)
    dt, n = (b["time_ms"] - a["time_ms"]) / 1000, b["total_frames"] - a["total_frames"]
    print(f"{b['app'] or 'no app'}: {n / dt:.1f} frames/s on the screen, {(b['replaced'] - a['replaced']) / dt:.1f} replaced before they were shown" +
          (f", {(b['present_us'] - a['present_us']) / n / 1000:.1f} ms from present to screen" if n else ""))


def parser():
    ap = argparse.ArgumentParser(description="Send apps to an SBC Launcher and work with it", epilog="More at the top of this file.")
    ap.add_argument("--host", default=os.environ.get("PAPP_HOST"), help="address of the board, or PAPP_HOST")
    ap.add_argument("--tcp-port", type=int, default=3234)
    ap.add_argument("--token", default=os.environ.get("PAPP_DEVLINK_TOKEN"), help="its six-digit PIN, or PAPP_DEVLINK_TOKEN")
    ap.add_argument("--no-time", action="store_true", help="do not offer this PC's time to a board whose clock was never set")
    sub = ap.add_subparsers(dest="cmd", required=True)
    for c in ("info", "ping", "status", "crash-clear", "reboot"):
        sub.add_parser(c)
    sub.add_parser("ls").add_argument("path", nargs="?", default="/sd")
    for c in ("stat", "mkdir", "rm"):
        sub.add_parser(c).add_argument("path")
    for c, x, y in (("mv", "src", "dst"), ("put", "local", "remote"), ("get", "remote", "local")):
        p = sub.add_parser(c)
        p.add_argument(x)
        p.add_argument(y)
    p = sub.add_parser("run")
    p.add_argument("path")
    p.add_argument("args", nargs="*")
    sub.add_parser("stop").add_argument("--grace", type=int, default=2000, help="ms before it is ended by force")
    sub.add_parser("crash", help="how the last app crashed").add_argument("--elf", help="the .elf that papp_build.py left")
    sub.add_parser("shot").add_argument("out", nargs="?", default="screenshot.png")
    sub.add_parser("log", help="what apps say, until Ctrl+C").add_argument("--seconds", type=float, default=0)
    sub.add_parser("frames", help="frame rate and delay of the running app").add_argument("--seconds", type=float, default=2)
    p = sub.add_parser("input", help="press buttons, or see what is connected")
    p.add_argument("what", choices=["state", "pad", "key", "text", "mouse"])
    p.add_argument("value", nargs="?", default="", help="pad: A+START; key: ENTER, a, 0x28; mouse: dx,dy[,wheel][,LEFT]")
    p.add_argument("--player", type=int, default=0, help="0 to 3")
    p.add_argument("--hold", type=int, default=100, help="ms")
    p = sub.add_parser("deploy", help="check, send, run, show the log")
    p.add_argument("file")
    p.add_argument("--dest")
    p.add_argument("--timeout", type=float, default=30, help="seconds; 0 = none")
    p.add_argument("--inject", action="append", default=[], metavar="MS:KIND:VALUE", help="500:pad:A+START, 800:key:ENTER, 900:text:hi (repeatable)")
    p.add_argument("args", nargs="*")
    return ap


def command(dl, a):
    c = a.cmd
    if c in ("info", "status"):
        print(json.dumps(dl.json(INFO if c == "info" else STATUS), indent=2))
    elif c == "ping":
        print(dl.request(PING).decode())
    elif c == "ls":
        entries, more = dl.ls(a.path)
        for e in sorted(entries, key=lambda e: (not e["d"], e["n"].lower())):
            print(f"{'<dir>' if e['d'] else e['s']:>12}  {e['n']}{'/' if e['d'] else ''}")
        if more:
            print("(there are more)")
    elif c == "stat":
        print(dl.request(STAT, a.path.encode()).decode())
    elif c in ("mkdir", "rm"):
        dl.request(MKDIR if c == "mkdir" else RM, a.path.encode())
    elif c == "mv":
        dl.request(RENAME, a.src.encode() + b"\0" + a.dst.encode())
    elif c == "put":
        if a.local.endswith(".papp"):
            check_app(dl, a.local)
        dl.put(a.local, a.remote)
    elif c == "get":
        data = dl.get(a.remote)
        with open(a.local, "wb") as f:
            f.write(data)
        print(f"{len(data):,} bytes -> {a.local}", file=sys.stderr)
    elif c == "run":
        dl.run(a.path, a.args)
    elif c == "stop":
        dl.stop(a.grace)
    elif c == "crash":
        print_crash(dl.json(CRASH)["text"], a.elf)
    elif c == "crash-clear":
        dl.request(CRASH_CLEAR)
    elif c == "reboot":
        print(dl.request(REBOOT).decode())
    elif c == "shot":
        w, h, png = dl.shot()
        with open(a.out, "wb") as f:
            f.write(smaller_png(png))
        print(f"{w}x{h} -> {a.out}", file=sys.stderr)
    elif c == "frames":
        cmd_frames(dl, a.seconds)
    elif c == "input":
        if a.what == "state":
            print(dl.json(INPUT, bytes([INPUT_STATE]))["devices"])
        else:
            send_input(dl, a.what, a.value, a.player, a.hold)
    elif c == "log":
        end = time.time() + a.seconds if a.seconds else None
        while dl.alive and (not end or time.time() < end):
            time.sleep(0.1)
        if not dl.alive:
            raise DevLinkError("the board closed the connection")
    elif c == "deploy":
        return cmd_deploy(dl, a)
    return 0


def main():
    for s in (sys.stdout, sys.stderr):               # a log may hold any character
        if hasattr(s, "reconfigure"):
            s.reconfigure(encoding="utf-8", errors="replace")
    ap = parser()
    a = ap.parse_args()
    if not a.host:
        ap.error("which board? Use --host ADDRESS or set PAPP_HOST")
    dl = None
    try:
        dl = DevLink(a.host, a.token or getpass.getpass("PIN of the board: "), a.tcp_port, print_log,
                     lambda ev: print(f"EVENT {json.dumps(ev)}", file=sys.stderr))
        if not a.no_time:
            now = time.time()
            dl.request(TIME, struct.pack("<qq", int(now + time.localtime(now).tm_gmtoff), int(now)))
        return command(dl, a)
    except (DevLinkError, OSError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 125
    except KeyboardInterrupt:
        return 130
    finally:
        if dl:
            dl.close()


if __name__ == "__main__":
    sys.exit(main())
