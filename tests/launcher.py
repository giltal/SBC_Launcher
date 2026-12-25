#!/usr/bin/env python3
"""Drives a running or its own lx-core through lx-ctl and checks what comes back.
  launcher.py --bin DIR --apps DIR [--headless] [--launches N]
Works on a PC (--headless) and, from tests/board/run.sh, against the board (--remote COMMAND)."""
import argparse, os, re, shlex, struct, subprocess, sys, tempfile, time, zlib
ap = argparse.ArgumentParser()
ap.add_argument('--bin'); ap.add_argument('--apps'); ap.add_argument('--headless', action='store_true')
ap.add_argument('--remote', help='runs a shell command on the board, e.g. "ssh root@board"'); ap.add_argument('--launches', type=int, default=200)
ap.add_argument('--keep', help='folder for the screenshots')
a = ap.parse_args()
tmp = tempfile.mkdtemp(); keep = a.keep or tmp; failed = []; core = None
sock = '/run/lx-core.sock' if a.remote else tmp + '/s'
A = a.apps; slow = 2000 if a.remote else 0        # every command is an SSH call

def ctl(*w, background=False, timeout=60):
    cmd = [a.bin + '/lx-ctl', '-s', sock, *map(str, w)]
    if a.remote: cmd = shlex.split(a.remote) + [shlex.join(cmd)]
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding='utf-8', errors='replace')
    if background: return p
    return p.communicate(timeout=timeout)[0]
def end(out):
    m = re.search(r'END exit (-?\d+) signal (\d+) forced (\d) oom (\d) frames (-?\d+) ms (\d+)(?: why (.*))?', out)
    return dict(zip(('code', 'signal', 'forced', 'oom', 'frames', 'ms'), map(int, m.groups()[:6])), why=m.group(7) or '') if m else {}
def run(*w, stop=None, after=0.5, timeout=60):
    p = ctl('run', *w, background=True)
    if stop is not None: time.sleep(after); ctl('stop', stop)
    out = p.communicate(timeout=timeout)[0]
    return out, end(out)
def check(name, ok, detail=''):
    print(('PASS ' if ok else 'FAIL ') + name + ('' if ok else '\n' + str(detail)), flush=True)
    if not ok: failed.append(name)
def status(): return dict(re.findall(r'(\w+) (\S+)', ctl('status')))
def shot(name):
    f = keep + '/' + name + '.png'; r = '/tmp/lx-shot.png' if a.remote else f
    if not ctl('shot', r).startswith('1'): return None
    if a.remote: open(f, 'wb').write(subprocess.run(shlex.split(a.remote) + ['cat ' + r], stdout=subprocess.PIPE).stdout)
    d = open(f, 'rb').read(); w, h = struct.unpack('>II', d[16:24]); n = struct.unpack('>I', d[33:37])[0]
    px = zlib.decompress(d[41:41 + n]); return w, h, lambda x, y: tuple(px[y * (1 + w * 3) + 1 + x * 3 + i] for i in range(3))
def near(c, want): return all(abs(p - q) <= 8 for p, q in zip(c, want))

if a.headless:
    core = subprocess.Popen([a.bin + '/lx-core', '--headless', '--no-cgroup', '--run', a.bin + '/lx-run', '--socket', sock, '--profile', os.path.dirname(os.path.abspath(__file__)) + '/../boards/rock2f.toml'], stderr=open(tmp + '/core.log', 'w'))
    for _ in range(100):
        if os.path.exists(sock): break
        time.sleep(0.02)
try:
    o, e = run(A + '/hello.papp', 'a b', '')
    check('hello runs, with its arguments', e.get('code') == 0 and 'argv[1] = a b' in o and 'argv[2] = \n' in o and 'rock2f' in o and 'relocated pointer table works' in o, o)
    o, e = run(A + '/hello.papp', 'crash')
    check('a crash ends only the app, and says where', e.get('signal') == 11 and 'crashing on purpose' in o and re.search(r'CRASH signal SEGV address 0x0\n  at \S+ = \S*hello\.papp \+ 0x', o), o)
    o, e = run(A + '/selftest.papp', 'overflow'); check('a stack overflow in a thread is reported', e.get('signal') == 11 and 'CRASH signal SEGV' in o, o)
    o, e = run(A + '/hello.papp', 'loop', stop=2000); check('stop: the app leaves by itself', e.get('code') == 7 and not e['forced'] and e['ms'] < 1500 + slow, o)
    o, e = run(A + '/hello.papp', 'hang', stop=300); check('stop: a hung app is forced out', e.get('forced') == 1 and e['signal'] == 9 and e['ms'] < 1800 + slow, o)
    o, e = run(A + '/hello.papp', 'leak'); check('leak ends normally', e.get('code') == 0, o)
    o, e = run(A + '/selftest.papp', 'code'); check('all 32 bits of the exit code arrive', e.get('code') == 0x12345678, o)
    o, e = run(A + '/selftest.papp', 'relaunch'); check('RELAUNCH starts it again without arguments', 'first run' in o and 'selftest: 0 failed' in o and e.get('code') == 0, o)
    o, e = run(A + '/selftest.papp'); check('selftest: drawing, files, memory, cores', e.get('code') == 0 and 'FAIL' not in o, o)
    o, e = run(A + '/thread_test.papp'); check('thread_test (P4)', e.get('code') == 0 and o.count('ok  ') >= 7, o)
    o, e = run(A + '/thread_test.papp', 'leave'); check('thread_test leave: threads left running', e.get('code') == 3 and not e['forced'], o)
    o, e = run(A + '/thread_test.papp', 'exit'); check('thread_test exit: a worker ends the app', e.get('code') == 7, o)
    o, e = run(A + '/thread_test.papp', 'spin', stop=2000); check('thread_test spin: stop with busy threads', e.get('code') == 4, o)
    for f, why in (('nothere.papp', 'cannot open'), ('text.papp', ''), ('plain.papp', 'not an app'), ('needs.papp', 'needs the interface NOPE')):
        o, e = run(A + '/' + f); check(f'{f} is refused by name', e.get('code') in (124, 125, 126) and e['why'] and why in e['why'], o)

    for w, h, mode, box, corner in ((320, 240, 'fit', (240, 0, 1440, 1080), 4.5), (320, 240, 'integer', (320, 60, 1280, 960), 4), (320, 240, 'stretch', (0, 0, 1920, 1080), 6),
                                    (320, 240, 'none', (800, 420, 320, 240), 1), (160, 102, 'fit', (113, 0, 1694, 1080), 10.59)):
        p = ctl('run', A + '/gfx_demo.papp', w, h, mode, 3, background=True); time.sleep(1.2)
        s = shot(f'gfx-{w}x{h}-{mode}'); o = p.communicate()[0]; e = end(o); ok = False
        if s and s[:2] == (1920, 1080):
            g = s[2]; x, y, bw, bh = box; q = int(8 * corner)
            ok = near(g(x + q, y + q), (255, 255, 0)) and near(g(x + bw - 1 - q, y + bh - 1 - q), (255, 0, 255)) and near(g(x + bw // 2, y + int(6 * bh / h)), (0, 255, 0)) \
                and near(g(x + 1, y + bh // 2), (255, 255, 255) if corner > 2 else g(x + 1, y + bh // 2)) and (not x or g(x - 2, y + bh // 2) == (0, 0, 0)) and (not y or g(960, y - 2) == (0, 0, 0))
        fps = float((re.search(r'= ([\d.]+) fps', o) or [0, 0])[1])
        check(f'gfx_demo (P4) {w}x{h} {mode}: picture right', ok and e.get('code') == 0, o)
        check(f'gfx_demo (P4) {w}x{h} {mode}: {fps} fps', 58.5 < fps < 62, o)
    time.sleep(0.1)      # its last picture leaves with the next refresh
    check('home is back afterwards', status().get('visible') == 'home' and status().get('buffers') == '0', status())

    p = ctl('run', A + '/gfx_demo.papp', 640, 480, 'fit', 8 if a.remote else 3, background=True); time.sleep(0.8); ctl('freeze'); time.sleep(0.15)
    f0 = status()['frames']; time.sleep(0.5); f1 = status()['frames']; vis = status()['visible']; ctl('thaw'); time.sleep(0.4); f2 = status()['frames']; o = p.communicate()[0]
    check('freeze holds the app and its picture; thaw goes on', f0 == f1 and vis == 'app' and int(f2) > int(f1) + 10 and end(o).get('code') == 0, (f0, f1, f2, vis, o))
    p = ctl('run', A + '/gfx_demo.papp', background=True); time.sleep(0.5); ctl('freeze'); ctl('stop', 1000); o = p.communicate()[0]; check('stop reaches a frozen app', end(o).get('code') == 0 and not end(o)['forced'], o)
    if not a.headless:
        o, e = run(A + '/selftest.papp', 'eat'); got = [int(x) for x in re.findall(r'(\d+) MB', o)]
        check(f'the memory limit ends only the app, at {got[-1] if got else 0} MB', e.get('oom') == 1 and e['signal'] == 9 and 600 <= got[-1] <= 704, o[-400:])
        o, e = run(A + '/selftest.papp', 'pin'); print(re.sub('(?m)^', '  | ', o.strip())); check('threads stay on their cores', e.get('code') == 0, o)
    p = ctl('run', A + '/hello.papp', 'loop', background=True); time.sleep(0.2 + slow / 2000); o = ctl('run', A + '/hello.papp'); ctl('stop'); p.wait(); check('one app at a time', 'busy' in o, o)

    run(A + '/hello.papp'); s0 = status(); t = time.time(); bad = 0
    if a.remote:      # one SSH call for all of them
        n = a.launches // 5; L = f'{a.bin}/lx-ctl'; script = f'''i=0; while [ $i -lt {n} ]; do
{L} run {A}/hello.papp | grep -q "exit 0 signal 0" || echo BAD; {L} run {A}/hello.papp crash | grep -q "signal 11" || echo BAD; {L} run {A}/hello.papp leak | grep -q "exit 0 signal 0" || echo BAD
{L} run {A}/thread_test.papp leave | grep -q "exit 3" || echo BAD; ({L} run {A}/hello.papp hang | grep -q "forced 1" || echo BAD) & usleep 30000; {L} stop 20 > /dev/null; wait; i=$((i+1)); done'''
        bad = subprocess.run(shlex.split(a.remote) + [script], stdout=subprocess.PIPE, text=True).stdout.count('BAD')
    else:
        for i in range(a.launches // 5):
            bad += run(A + '/hello.papp')[1].get('code') != 0; bad += run(A + '/hello.papp', 'crash')[1].get('signal') != 11; bad += run(A + '/hello.papp', 'leak')[1].get('code') != 0
            bad += run(A + '/thread_test.papp', 'leave')[1].get('code') != 3; bad += run(A + '/hello.papp', 'hang', stop=20, after=0.03)[1].get('forced') != 1
    s1 = status(); n = int(s1['launches']) - int(s0['launches'])
    check(f"{n} launches with crash, hang and leak, {bad} wrong; launcher memory {s0['rss_kb']} -> {s1['rss_kb']} KB, descriptors {s0['fds']} -> {s1['fds']}, {(time.time()-t)*1000/max(n,1):.0f} ms each",
          not bad and n >= a.launches // 5 * 5 and int(s1['rss_kb']) - int(s0['rss_kb']) <= 128 and s1['fds'] == s0['fds'] and s1['buffers'] == '0', (s0, s1))
    if core:
        p = ctl('run', A + '/thread_test.papp', 'spin', background=True); time.sleep(0.4); pid = int(status()['pid']); core.kill(); core.wait(); time.sleep(0.2)
        check('the app dies with the launcher', not os.path.exists(f'/proc/{pid}') or open(f'/proc/{pid}/stat').read().split()[2] == 'Z')
finally:
    if core: core.poll() is None and (ctl('quit'), core.wait(5))
if core: print(open(tmp + '/core.log').read()[-3000:])
print(f'{len(failed)} failed' + (': ' + '; '.join(failed) if failed else '')); sys.exit(bool(failed))
