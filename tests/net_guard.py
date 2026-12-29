#!/usr/bin/env python3
"""sbc-ethernet's stuck(): an adapter that cannot send is connected anew, one that works or fails once is left alone. No board needed."""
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
sys.exit(bool(bad))
