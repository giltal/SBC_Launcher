#!/usr/bin/env python3
"""sbc-ethernet's stuck(): an adapter that cannot send is connected anew, one that works or fails once is left alone; slower(): USB 2 speed where the board asks for it. No board needed."""
import os, re, subprocess, sys, tempfile
src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../os/board/common/overlay-dev/usr/bin/sbc-ethernet"), encoding="utf-8").read()
f = re.search(r"(?ms)^stuck\(\) \{.*?^\}", src)[0]; bad = 0
def run(counts):
    with tempfile.TemporaryDirectory() as t:
        usb = t + "/usb2/2-1"; net = usb + "/2-1:1.0/net/eth0"; os.makedirs(net + "/statistics"); os.symlink("../..", net + "/device"); open(usb + "/authorized", "w").write("1\n")
        s = f.replace("/run/", t + "/").replace("/dev/kmsg", t + "/log").replace("sleep 1", f"cp {usb}/authorized {t}/off")
        for c in counts: s += f"\necho {c} > {net}/statistics/tx_errors; stuck {net} eth0 && echo anew || echo -"
        out = subprocess.run(["sh", "-c", s], capture_output=True, text=True); return out.stdout.split() if not out.stderr else out.stderr, os.path.exists(t + "/off") and open(t + "/off").read().strip(), open(usb + "/authorized").read().strip()
for what, counts, want in (("works", [0, 0, 0, 0], (["-"] * 4, False, "1")), ("a few errors, then well again", [3, 4, 4, 4, 9, 9], (["-"] * 6, False, "1")),
        ("does not send any more: off, then on, once", [0, 5, 9, 12, 0, 0], (["-", "-", "-", "anew", "-", "-"], "0", "1"))):
    r = run(counts); ok = r == want; bad += not ok; print("PASS" if ok else "FAIL", "network adapter", what + ("" if ok else f": {r}"))

f = re.search(r"(?ms)^slower\(\) \{.*?^\}", src)[0]
def usb(speeds, want="1"):                     # the speeds the adapter shows at each look; "off" = the port was switched off, and on again
    with tempfile.TemporaryDirectory() as t:
        u = t + "/usb2/2-1"; net = u + "/2-1:1.0/net/eth0"; port = t + "/usb2/port1"; os.makedirs(net); os.makedirs(port); os.symlink("../..", net + "/device"); os.symlink("../port1", u + "/port"); open(port + "/disable", "w").write("0\n")
        s = f"ETHERNET_USB2={want}\n" + f.replace("/run/", t + "/").replace("/dev/kmsg", t + "/log").replace("sleep 4", f"cat {port}/disable > {t}/off")
        for v in speeds: s += f"\nrm -f {t}/off; echo {v} > {u}/speed; slower {net} eth0; [ -f {t}/off ] && echo off$(cat {t}/off)$(cat {port}/disable) || echo -"
        out = subprocess.run(["sh", "-c", s], capture_output=True, text=True); return out.stdout.split() if not out.stderr else out.stderr
for what, a, want in (("at USB 2 speed is left alone", ([480, 480],), ["-", "-"]), ("at USB 3 speed is slowed down, also when plugged in again", ([5000, 480, 5000, 480, 5000, 480, 5000],), ["off10", "-", "off10", "-", "off10", "-", "off10"]),
        ("that knows only USB 3 is left alone after three tries", ([5000] * 5,), ["off10"] * 3 + ["-"] * 2), ("stays fast on a board that does not ask for it", ([5000, 5000], ""), ["-", "-"])):
    r = usb(*a); ok = r == want; bad += not ok; print("PASS" if ok else "FAIL", "network adapter", what + ("" if ok else f": {r}"))

f = re.search(r"(?ms)^names\(\) \{.*?^\}", src)[0]
C, W = "nameserver 10.0.0.1 # eth0", "nameserver 10.9.0.1 # wlan0"
def servers(looks):                            # eth0 at each look: 1 = cable in, 0 = cable out, None = no adapter. The list after it, and whether the client was asked to renew
    with tempfile.TemporaryDirectory() as t:
        os.makedirs(t + "/etc"); os.makedirs(t + "/net/eth0"); os.makedirs(t + "/net/wlan0"); open(t + "/net/wlan0/carrier", "w").write("1\n"); open(t + "/etc/resolv.conf", "w").write("search home # eth0\n" + C + "\n" + W + "\n")
        open(t + "/udhcpc-eth0.pid", "w").write("77\n")
        s = f.replace("/run/", t + "/").replace("/etc/resolv.conf", t + "/etc/resolv.conf").replace("/sys/class/net/", t + "/net/").replace("kill -USR1", f"renew"); s = f"renew() {{ echo '{C}' >> {t}/etc/resolv.conf; echo renew$1; }}\n" + s
        for v in looks: s += f"\nmkdir -p {t}/net/eth0; " + (f"rm -r {t}/net/eth0" if v is None else f"echo {v} > {t}/net/eth0/carrier") + f"; names; echo $(grep -c . {t}/etc/resolv.conf):$(sed -n 's/.*# //p' {t}/etc/resolv.conf | sort | tr '\\n' ,)"
        out = subprocess.run(["sh", "-c", s], capture_output=True, text=True); return out.stdout.split() if not out.stderr else out.stderr
for what, looks, want in (("cable in: its name server stays", [1, 1], ["3:eth0,eth0,wlan0,"] * 2), ("adapter pulled out: only Wi-Fi's is asked", [1, None, None], ["3:eth0,eth0,wlan0,", "1:wlan0,", "1:wlan0,"]),
        ("cable pulled out, then in again: it comes back, once", [0, 0, 1, 1], ["1:wlan0,", "1:wlan0,", "renew77", "2:eth0,wlan0,", "2:eth0,wlan0,"])):
    r = servers(looks); ok = r == want; bad += not ok; print("PASS" if ok else "FAIL", "name servers,", what + ("" if ok else f": {r}"))

# Wi-Fi's client is started by a script that keeps secrets (umask 077), but the list of name servers it writes is for the apps too
with tempfile.TemporaryDirectory() as t:
    ev = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../os/board/common/overlay-dev/usr/bin/sbc-wifi-event"), encoding="utf-8").read().replace("/run/", t + "/")
    subprocess.run(["sh", "-c", f"umask 077; udhcpc() {{ echo x > {t}/resolv.conf; }}\nset -- wlan0 CONNECTED\n" + ev]); m = oct(os.stat(t + "/resolv.conf").st_mode & 0o777); ok = m == "0o644"; bad += not ok
    print("PASS" if ok else "FAIL", "name servers, apps may read them when Wi-Fi is the first network" + ("" if ok else ": " + m))
sys.exit(bool(bad))
