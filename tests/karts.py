"""Space Karting HD, two consoles in one race over a stand-in for ESP-NOW that loses and delays packets.
python3 tests/karts.py --bin build/pc --apps build/apps-pc [--keep FOLDER]"""
import random, socket, threading
import uikit
from uikit import *
air = tmp + '/air'; os.makedirs(air); APP = a.apps + '/spacekarting_hd.papp'
class Console:
    def __init__(s, no, lost=8, delay=12):
        s.no = no; s.d = f'{tmp}/c{no}'; os.makedirs(s.d + '/sd'); s.sock = s.d + '/s'; prog = s.d + '/radio'; s.out = ''; s.app = None
        open(prog, 'w').write(f'#!/bin/sh\nexec python3 {here}/air.py {air} {no} {lost} {delay} "$@"\n'); os.chmod(prog, 0o755)
        s.core = subprocess.Popen([a.bin + '/lx-core', '--headless', '--no-cgroup', '--run', a.bin + '/lx-run', '--socket', s.sock, '--maps', here + '/../core', '--profile', here + '/../boards/rock2f.toml', '--scan', a.bin + '/lx-scan', '--sd', s.d + '/sd', '--data', s.d, '--home-text', s.d + '/home.txt', '--espnow', prog], stderr=open(s.d + '/log', 'w'))
        wait(lambda: os.path.exists(s.sock))
    def ctl(s, *w): return subprocess.run([a.bin + '/lx-ctl', '-s', s.sock, *map(str, w)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding='utf-8', errors='replace', timeout=30).stdout
    def run(s, *w):
        s.out = ''; s.app = subprocess.Popen([a.bin + '/lx-ctl', '-s', s.sock, 'run', APP, 'nosound', *map(str, w)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding='utf-8', errors='replace'); p = s.app
        def read():
            for l in p.stdout: s.out += l
        s.t = threading.Thread(target=read, daemon=True); s.t.start()
    def says(s, what, t=30): return wait(lambda: re.search(what, s.out), t)
    def stop(s): s.ctl('stop', 3000); s.t.join(10); m = re.search(r'END exit (-?\d+) signal (\d+)', s.out); return m and m.group(2) == '0'
    def pad(s, *names):
        for n in names: s.ctl('input', 'pad', 1, hex(1 << BTN[n])); time.sleep(0.15); s.ctl('input', 'pad', 1, '0'); time.sleep(0.15)
    def shot(s, n): s.ctl('shot', f'{keep}/{n}.png')
    def results(s): return re.findall(r'result (\d) (.+) ([0-9.]+)\n', s.out)
c1, c2 = Console(1), Console(2)
def told(c): return '\n'.join(l for l in c.out.splitlines() if not re.search('pictures/s|ground|triangles', l))[-1500:]
def check2(name, ok): check(name, ok, '' if ok else '--- 1\n' + told(c1) + '\n--- 2\n' + told(c2))
uikit.screen = lambda: ''
def moved(c): return [tuple(map(float, m)) for m in re.findall(r'moved: mine ([0-9.]+) \(max ([0-9.]+)\), others ([0-9.]+)', c.out)]
part = lambda p: not a.part or a.part == p
try:
    if part('race'):                                    # a whole race, flown by the computer on both, the other's track is another one
        c1.run('auto', 'host', 2, 'track', 1, 'laps', 1, 'rivals', 2, 'driver', 0); c2.run('auto', 'join', 'track', 0, 'driver', 0)
        check2('the second finds the race and joins it, as another driver', c1.says('joined as (?!VEGA)|joined as') and c2.says('race 1 with others')); time.sleep(12); c1.shot('race-host'); c2.shot('race-guest')
        ok = c1.says('result 4', 150) and c2.says('result 4', 15); r1, r2 = c1.results()[:4], c2.results()[:4]; print('  | host ', r1, '\n  | guest', r2)
        check2('both see the same places and times at the end', ok and len(r1) == 4 and [x[:2] for x in r1] == [x[:2] for x in r2] and all(abs(float(x[2]) - float(y[2])) < 0.02 for x, y in zip(r1, r2)))
        for l in re.findall(r'net: role.*', c2.out)[-2:]: print('  |', l)
        m = moved(c2); check2('corrections stay small', bool(m) and max(x[0] for x in m) < 0.5)
        check2('the next race starts by itself', c1.says('race 2 with others', 20) and c2.says('race 2 with others', 5)); c1.shot('race2-host')
        time.sleep(1); c1.pad('START', 'UP', 'UP', 'A'); check2('the host leaves: the other is told, and looks for a race again', c2.says('the host left', 5)); time.sleep(0.6); c2.shot('host-left'); check2('both end properly', c1.stop() and c2.stop())
    if part('gone'):                                    # ended by the launcher, the host cannot say so: ABI, send() then returns PAPP_E_EXIT
        c1.run('auto', 'host', 2); c2.run('auto', 'join'); check2('a race', c2.says('race 1 with others', 60)); time.sleep(6); c1.ctl('stop', 3000); time.sleep(3); c2.shot('no-word')
        check2('a host that says nothing more: the race waits 20 s, then the other looks for a race again', 'is gone' not in c2.out and c2.says('the host is gone', 25)); time.sleep(0.4); c2.shot('gone'); c1.run('auto', 'host', 2); check2('and finds the next one', c2.says(r'joining(.|\n)*joining(.|\n)*race 1 with others', 60)); check2('both end properly', c1.stop() and c2.stop())
    if part('menu'):                                    # by hand, from the menu
        for c in c1, c2: c.run('laps', 1); c.says(r'pictures/s', 60); c.pad('A')
        c1.shot('menu'); c1.pad('DOWN', 'A'); time.sleep(0.5); c1.shot('host-alone'); c2.pad('DOWN', 'DOWN', 'A'); time.sleep(1.5); c2.shot('found'); c2.pad('A'); check2('joined by hand', c1.says('joined as', 10)); time.sleep(0.8); c1.shot('host-two'); c2.shot('joined')
        c1.pad('A'); check2('the host starts the race', c2.says('race 1 with others', 10)); time.sleep(5); c2.pad('START'); time.sleep(0.4); c2.shot('pause-guest')
        n = len(c1.out); time.sleep(4); check2("the other's menu does not stop the race, nor lose the player", 'quiet' not in c1.out[n:] and 'WAITING' not in c2.out); c2.pad('B')
        c2.pad('START', 'UP', 'UP', 'A'); check2('who quits the race is reported, and the race goes on', c1.says(r'net: \w+ left', 10)); time.sleep(0.5); c1.shot('left-alone')
        check2('both end properly', c1.stop() and c2.stop())
    if part('junk'):                                    # somebody sends rubbish, some of it nearly right
        x = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM); x.bind(air + '/9'); x.settimeout(0.2); rnd = random.Random(5); end = [0]; seen = [0]; bad = [0]
        def junk():
            while not end[0]:
                try: p = x.recv(4096)
                except OSError: continue
                seen[0] += 1; d = bytearray(p)
                if len(d) < 25: continue
                t = d[10]
                for _ in range(rnd.choice((1, 3, 20))): d[rnd.randrange(23 if t in (3, 5) else 19, len(d))] = rnd.choice((0, 255, 127, 128, rnd.randrange(256)))        # the same sender, race and session, other contents
                if t == 5: d[35:39] = (int.from_bytes(d[35:39], 'little') + 1).to_bytes(4, 'little')
                for o in 1, 2:
                    if o != p[6]:
                        try: x.sendto(bytes(d if rnd.random() < 0.7 else d[:rnd.randrange(7, len(d))]), socket.MSG_DONTWAIT, f'{air}/{o}'); bad[0] += 1
                        except OSError: pass
        th = threading.Thread(target=junk); th.start(); c1.run('auto', 'host', 2, 'laps', 1); c2.run('auto', 'join'); ok = c2.says('race 1 with others', 40); time.sleep(20)
        alive = c1.app.poll() is None and c2.app.poll() is None; end[0] = 1; th.join(); print(f'  | {bad[0]} damaged packets'); check2('damaged packets do no harm', ok and alive and bad[0] > 200 and 'CRASH' not in c1.out + c2.out); check2('both end properly', c1.stop() and c2.stop())
finally:
    for c in c1, c2: c.ctl('quit'); c.core.wait(10)
print(f'{len(failed)} failed'); sys.exit(bool(failed))
