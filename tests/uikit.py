"""What the tests of the screens share: a launcher without a display, its pad, keyboard and mouse, and what it shows."""
import argparse, os, re, shutil, struct, subprocess, sys, tempfile, time, zlib
ap = argparse.ArgumentParser(); ap.add_argument('--bin', required=True); ap.add_argument('--apps', required=True); ap.add_argument('--icons'); ap.add_argument('--keep'); ap.add_argument('--part')
a = ap.parse_args(); a.bin, a.apps = map(os.path.abspath, (a.bin, a.apps)); here = os.path.dirname(os.path.abspath(__file__)); tmp = tempfile.mkdtemp(); keep = os.path.abspath(a.keep or tmp); os.makedirs(keep, exist_ok=True); failed = []
sd = tmp + '/sd'; data = tmp + '/data'; os.makedirs(sd + '/apps'); os.makedirs(data)

def ctl(*w): return subprocess.run([a.bin + '/lx-ctl', '-s', tmp + '/s', *map(str, w)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding='utf-8', errors='replace', timeout=30).stdout
def screen(): return re.sub('[\uE000-\uF8FF] *', '', ctl('screen'))      # without the symbols
def where(): return re.search(r'screen (\w+)', screen()).group(1)
def ring():                                             # the text of what has the ring
    m = re.search(r'^> ?(.*)$', screen(), re.M); return m.group(1) if m else None
def wait(f, t=5):
    end = time.time() + t
    while time.time() < end:
        if f(): return True
        time.sleep(0.03)
    return False
def running(): return dict(re.findall(r'(\w+) (\S+)', ctl('status'))).get('app', '-') not in ('-', 'none', '0')
def check(name, ok, detail=''):
    print(('PASS ' if ok else 'FAIL ') + name + ('' if ok else '\n' + str(detail) + '\n' + screen()), flush=True)
    if not ok: failed.append(name)
BTN = dict(A=0, B=1, X=2, Y=3, L1=4, R1=5, L2=6, R2=7, SELECT=8, START=9, HOME=12, UP=16, DOWN=17, LEFT=18, RIGHT=19)
def pad(*names):
    for n in names: ctl('input', 'pad', 1, hex(1 << BTN[n])); ctl('input', 'pad', 1, '0')
def key(*codes):
    for c in codes: ctl('input', 'key', c, 1); ctl('input', 'key', c, 0)
def typed(t): key(*(4 + ord(c) - 97 if c.isalpha() else 0x2C for c in t))
def go(name, way=None):                                  # walk to it, as a person does
    if ring() == name: return True
    if way:                                             # in a list
        for _ in range(25):
            pad(way)
            if ring() == name: return True
        return False
    for _ in range(4): pad('UP')                        # over the whole screen, row by row
    for side in ('LEFT', 'RIGHT', 'LEFT', 'RIGHT', 'LEFT', 'RIGHT'):
        last = None
        for _ in range(12):
            r = ctl('screen')                           # changes with every step
            if ring() == name: return True
            pad(side)
            if re.sub('draws.*', '', ctl('screen')) == re.sub('draws.*', '', r): break
        pad('DOWN')
    return False
def png(f):
    d = open(f, 'rb').read(); w, h = struct.unpack('>II', d[16:24]); n = struct.unpack('>I', d[33:37])[0]; px = zlib.decompress(d[41:41 + n])
    return w, h, lambda x, y: tuple(px[y * (1 + w * 3) + 1 + x * 3 + i] for i in range(3))
def shot(n): time.sleep(0.05); ctl('shot', keep + '/' + n + '.png'); return png(keep + '/' + n + '.png')
def install(app, to, icon=None):
    d = sd + '/apps/' + to; os.makedirs(d); shutil.copy(a.apps + '/' + app + '.papp', d)
    i = a.icons and os.path.join(a.icons, icon or app, 'icon.png')
    if i and os.path.exists(i): shutil.copy(i, d)

extra = []; tail = []; wrap = []; card = sd                                    # how the launcher is started, and where it sees the card
def start():
    global core
    with open(tmp + '/scan', 'w') as f: f.write(f'#!/bin/sh\n[ "$1" != --cover ] || sleep 0.1\nexec {a.bin}/lx-scan "$@"\n')      # a cover comes after the list was drawn, as on a board
    os.chmod(tmp + '/scan', 0o755)
    core = subprocess.Popen([*wrap, a.bin + '/lx-core', *extra, '--headless', '--no-cgroup', '--run', a.bin + '/lx-run', '--socket', tmp + '/s', '--maps', here + '/../core', '--profile', here + '/../boards/rock2f.toml', '--scan', tmp + '/scan', '--icons', here + '/../core/icons', '--store', a.bin + '/lx-store', '--store-conf', here + '/../store/store.conf', '--sd', card, '--data', data, '--home-text', tmp + '/home.txt', '--once', tmp + '/once', '--wifi', tmp + '/wpa', '--bt', a.bin + '/lx-bt', *tail],
        stderr=open(tmp + '/log', 'a'))
    wait(lambda: os.path.exists(tmp + '/s') and re.search('installed|^Starting', screen(), re.M))
def stop(): ctl('quit'); core.wait(10); os.path.exists(tmp + '/s') and os.unlink(tmp + '/s')
def finish():
    ctl('quit')
    try: core.wait(5)
    except Exception: core.kill()
    if failed: print(open(tmp + '/log').read()[-3000:])
    shutil.rmtree(tmp, ignore_errors=True)
    print(f'{len(failed)} failed')
