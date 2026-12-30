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

# The move from 2.4 to 5 GHz (sbc-wifi-band): what the stand-in for wpa_cli is asked, and where the board is in the end
src5 = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../os/board/common/overlay-dev/usr/bin/sbc-wifi-band"), encoding="utf-8").read()
def band(nets, freq=2412, works=True, last=None, load=0, stops=True):
    with tempfile.TemporaryDirectory() as t:
        os.makedirs(t + "/net/wlan0/statistics"); open(t + "/net/wlan0/statistics/rx_bytes", "w").write("5\n"); open(t + "/freq", "w").write(f"{freq}\n"); open(t + "/list", "w").write(""); open(t + "/load", "w").write(f"{load}\n")
        open(t + "/scan", "w").write("bssid / frequency / signal level / flags / ssid\n" + "".join(f"02:00\t{f}\t{s}\t[WPA2]\t{n}\n" for f, s, n in nets))
        open(t + "/board.toml", "w").write("[radio]\nbluetooth_stops_24ghz = true  # measured\n" if stops else "[radio]\n")
        if last is not None: open(t + "/wifi-band.last", "w").write(f"{last}\n")
        stub = f"""wpa_cli() {{ shift 2; case "$1" in
status) printf 'freq=%s\nssid=My net\nid=3\nwpa_state=COMPLETED\n' "$(cat {t}/freq)";; scan_results) cat {t}/scan;; signal_poll) echo "RSSI=$(awk -F'\t' -v f="$(cat {t}/freq)" '$2 == f {{ print $3; exit }}' {t}/scan)";; disconnect) echo off >> {t}/asked;;
set_network) echo "$4" > {t}/list; echo "list:$4" >> {t}/asked;;
reassociate|reconnect) echo again >> {t}/asked; l=$(cat {t}/list); if [ -z "$l" ]; then echo {freq} > {t}/freq; elif [ {int(works)} = 1 ]; then echo "$l" > {t}/freq; fi;; esac; }}
sleep() {{ n=$(cut -d. -f1 {t}/uptime); echo $((n + $1)).0 > {t}/uptime; l=$(cat {t}/load); if [ $l -gt 0 ]; then echo $((l - 1)) > {t}/load; echo $(($(cat {t}/net/wlan0/statistics/rx_bytes) + 900000)) > {t}/net/wlan0/statistics/rx_bytes; fi; }}
pidof() {{ return 1; }}
"""
        open(t + "/uptime", "w").write("1000.0\n"); s = "set -- wlan0\n" + stub + src5.replace("/usr/share/lx/", t + "/").replace("/run/", t + "/").replace("/sys/class/net/", t + "/net/").replace("/proc/uptime", t + "/uptime").replace("/dev/kmsg", t + "/log")
        r = subprocess.run(["sh", "-c", s], capture_output=True, text=True, timeout=60)
        asked = open(t + "/asked").read().split("\n")[:-1] if os.path.exists(t + "/asked") else []
        return r.stderr or (int(open(t + "/freq").read()), asked, int(float(open(t + "/uptime").read())) - 1000 >= 600)
down = ["list:2412", "off", "again", "list:"]; near = [(2412, -50, "My net"), (5180, -66, "My net")]
both, go = [(2412, -60, "My net"), (5180, -84, "My net")], ["list:5180", "again", "list:"]
for what, a, want in (("the same network on 5 GHz, weak: goes there, and is free again", dict(nets=both), (5180, go, False)), ("already on 5 GHz: stays", dict(nets=both, freq=5180), (5180, [], False)),
        ("5 GHz too weak: stays", dict(nets=[(5180, -88, "My net")]), (2412, [], False)), ("5 GHz only of somebody else: stays", dict(nets=[(5180, -50, "My net 5G"), (5200, -50, "Other")]), (2412, [], False)),
        ("the strongest of two", dict(nets=both + [(5500, -70, "My net")]), (5500, ["list:5500", "again", "list:"], False)), ("5 GHz does not take it: back to where it was", dict(nets=both, works=False), (2412, go + ["again"], False)),
        ("a move less than ten minutes ago: waits", dict(nets=both, last=990), (5180, go, True)), ("waits for a download to end", dict(nets=both, load=8), (5180, go, False)),
        ("where 2.4 GHz runs beside a pad, 5 GHz weak: stays", dict(nets=both, stops=False), (2412, [], False)), ("the same, 5 GHz good: goes there", dict(nets=near, stops=False), (5180, go, False)),
        ("the same, on weak 5 GHz: back to good 2.4 GHz, and is free again", dict(nets=both, freq=5180, stops=False), (2412, down, False)), ("the same, on 5 GHz between good and weak: stays", dict(nets=[(2412, -50, "My net"), (5180, -73, "My net")], freq=5180, stops=False), (5180, [], False)),
        ("the same, both weak: stays", dict(nets=[(2412, -80, "My net"), (5180, -80, "My net")], freq=5180, stops=False), (5180, [], False)), ("the same, 2.4 GHz does not take it: back on 5 GHz", dict(nets=both, freq=5180, stops=False, works=False), (5180, down + ["again"], False))):
    r = band(**a); ok = r == want; bad += not ok; print("PASS" if ok else "FAIL", "Wi-Fi band,", what + ("" if ok else f": {r}"))
sys.exit(bool(bad))
