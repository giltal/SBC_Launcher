#!/usr/bin/env python3
"""Drives a running or its own lx-core through lx-ctl and checks what comes back.
  launcher.py --bin DIR --apps DIR [--headless] [--launches N]
Works on a PC (--headless) and, from tests/board/run.sh, against the board (--remote COMMAND)."""
import argparse, math, os, re, shlex, struct, subprocess, sys, tempfile, time, zlib
ap = argparse.ArgumentParser()
ap.add_argument('--bin'); ap.add_argument('--apps'); ap.add_argument('--headless', action='store_true')
ap.add_argument('--remote', help='runs a shell command on the board, e.g. "ssh root@board"'); ap.add_argument('--launches', type=int, default=200)
ap.add_argument('--only', help='parts: apps,screen,sound,input,life,gpu,doom (default: all)')
ap.add_argument('--sd', help='with --headless: folder that the apps see as /sd')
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
def shot(name, then=None):      # then: what to do at once, before the picture is fetched
    f = keep + '/' + name + '.png'; r = '/tmp/lx-shot.png' if a.remote else f; ok = ctl('shot', r).startswith('1')
    if then: then()
    if not ok: return None
    if a.remote: open(f, 'wb').write(subprocess.run(shlex.split(a.remote) + ['cat ' + r], stdout=subprocess.PIPE).stdout)
    d = open(f, 'rb').read(); w, h = struct.unpack('>II', d[16:24]); n = struct.unpack('>I', d[33:37])[0]
    px = zlib.decompress(d[41:41 + n]); return w, h, lambda x, y: tuple(px[y * (1 + w * 3) + 1 + x * 3 + i] for i in range(3))
def near(c, want): return all(abs(p - q) <= 8 for p, q in zip(c, want))

if a.headless:
    core = subprocess.Popen((['unshare', '-rm', 'sh', os.path.dirname(os.path.abspath(__file__)) + '/with-sd.sh', a.sd] if a.sd else []) + [a.bin + '/lx-core', '--headless', '--no-cgroup', '--run', a.bin + '/lx-run', '--socket', sock, '--maps', os.path.dirname(os.path.abspath(__file__)) + '/../core', '--profile', os.path.dirname(os.path.abspath(__file__)) + '/../boards/rock2f.toml', '--home-text', tmp + '/home.txt', '--scan', a.bin + '/lx-scan', '--sd', tmp + '/card', '--data', tmp, '--log', tmp + '/core.log', '--ready', tmp + '/ready'], stderr=open(tmp + '/core.log', 'w'))
    for _ in range(100):
        if os.path.exists(sock): break
        time.sleep(0.02)
def part(n): return not a.only or n in a.only.split(',')
try:
    if part('apps'):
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

    if part('screen'):
        if a.headless:
            till = time.time() + 3                     # on a busy computer it comes a little after the socket
            while not os.path.exists(tmp + '/ready') and time.time() < till: time.sleep(0.02)
            check('the first picture is announced', os.path.exists(tmp + '/ready'))
            open(tmp + '/home.txt', 'w').write('SBC Launcher\n192.0.2.7\nDevLink PIN 123456\n' + 'x' * 300 + '\n'); ctl('home'); time.sleep(0.1); o = ctl('screen')
            check('the home screen shows the address given to it', '192.0.2.7' in o, o)
            o = ctl('card'); check('card and pad mappings can be read again', status().get('app') and 'nknown' not in o, o)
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

    if part('sound'):
        # -- sound: the output is recorded and its tones measured --
        def wav(name, secs):
            r = f'/tmp/{name}.wav' if a.remote else f'{keep}/{name}.wav'; return r, ctl('record', r, secs, background=True)
        def level(r, freqs, at=0.0, secs=0.5):
            d = subprocess.run(shlex.split(a.remote) + ['cat ' + r], stdout=subprocess.PIPE).stdout if a.remote else open(r, 'rb').read()
            s = struct.unpack(f'<{(len(d) - 44) // 2}h', d[44:])[::2]; s = s[int(at * 48000):int((at + secs) * 48000)]
            out = []
            for f in freqs:                                                   # Goertzel; 1 = full scale
                w = 2 * math.cos(2 * math.pi * f / 48000); x = y = 0.0
                for v in s: x, y = v + w * x - y, x
                out.append(math.sqrt(max(x * x + y * y - w * x * y, 0)) * 2 / len(s) / 32768)
            return out, len(s)
        r, rec = wav('mix', 3); time.sleep(0.2); o, e = run(A + '/audio_test.papp', 'mix', 6); rec.wait()
        check('audio_test mix (P4): four rates at once, no gaps', e.get('code') == 0 and o.count('underruns 0') == 4, o)
        v, n = level(r, (261.63, 329.63, 392.0, 523.25, 300, 700), 1.5 if a.remote else 1.0)
        check('  the chord is there and nothing else: ' + ' '.join(f'{x:.3f}' for x in v), all(0.165 < x < 0.185 for x in v[:4]) and max(v[4:]) < 0.004, n)
        o, e = run(A + '/audio_test.papp', 'cycles', 1000); check('audio_test cycles (P4)', e.get('code') == 0, o)
        o, e = run(A + '/audio_test.papp', 'block', stop=2000); check('audio_test block (P4): stop reaches a write that waits', e.get('code') == 0 and not e['forced'], o)
        o, e = run(A + '/selftest.papp', 'sound'); check('selftest sound: pause, clear, limits', e.get('code') == 0 and 'sound: 0 failed' in o, o)
        p = ctl('run', A + '/audio_test.papp', 'mix', 5, background=True); time.sleep(1); ctl('freeze'); time.sleep(0.2); r, rec = wav('frozen', 1); rec.wait(); ctl('thaw'); time.sleep(0.2)
        r2, rec = wav('thawed', 1); rec.wait(); o = p.communicate()[0]; q = level(r, (261.63,))[0][0]; l = level(r2, (261.63,))[0][0]
        check(f'freeze is silent, thaw plays on ({q:.3f}, {l:.3f}), no underrun counted', q < 0.001 and l > 0.1 and end(o).get('signal') == 0 and o.count('underruns 0') == 4, o)
        if a.remote:      # all cores busy: the mixer must still be in time
            l0 = status()['lost']; load = subprocess.Popen(shlex.split(a.remote) + ['P=; for i in 1 2 3 4 5 6 7 8; do sh -c "while :; do :; done" & P="$P $!"; done; read -r t a < /proc/uptime; sleep 6; read -r t b < /proc/uptime; kill $P; echo "idle $a $b"'], stdout=subprocess.PIPE, text=True); time.sleep(0.5)
            o, e = run(A + '/audio_test.papp', 'mix', 4); l1 = status(); w = load.communicate()[0].split(); idle = float(w[2]) - float(w[1]) if w[:1] == ['idle'] else 99      # core seconds in 6 s
            check(f"8 busy programs on the board ({idle:.1f} idle core seconds in 6 s): the output broke off {int(l1['lost']) - int(l0)} times", idle < 1 and l1['lost'] == l0 and l1['sound'] == 'alsa', (l0, l1, o)); print('  | ' + o.strip().replace('\n', '\n  | '))
        r, rec = wav('quiet', 2); ctl('volume', 50); p = ctl('run', A + '/audio_test.papp', 'mix', 3, background=True); rec.wait(); p.wait(); ctl('volume', 100)
        q = level(r, (261.63,), 1.3)[0][0]; check(f'volume 50 is a quarter ({q:.3f})', 0.042 < q < 0.047)

    if part('input'):
        # -- input by command: the same path to the app as a real device --
        N = 4                                                                  # a player no real pad has
        ctl('input', 'pad', N, '2')                                            # B held before it starts: not for the app
        wait = 900 + slow * 3 // 2; t0 = time.time(); p = ctl('run', A + '/selftest.papp', 'pads', wait, background=True); time.sleep(0.4 + slow / 2000)
        ctl('input', 'pad', N, '10001', 1000, -2000, 3000, -4000, 65535, 7); ctl('input', 'key', 4, 1); time.sleep(max(0, t0 + wait / 1000 + 0.6 + slow / 2000 - time.time()))
        for w in (('pad', N, '3'), ('pad', N, '0'), ('key', 0xE1, 1), ('key', 5, 1), ('key', 5, 0), ('key', 0xE1, 0), ('key', 4, 0)): ctl('input', *w)
        ctl('input', 'pad', N, '1'); ctl('freeze'); ctl('input', 'pad', N, '5'); ctl('input', 'pad', N, '1'); ctl('thaw'); ctl('input', 'pad', N, '0'); ctl('input', 'pad', N, '2'); time.sleep(0.2)
        ctl('input', 'pad', N, '1002'); time.sleep(0.2); m = ctl('screen'); shot('home-menu'); running = p.poll() is None; ctl('input', 'pad', N, '0')
        for w in ('20000', '0') * 3 + ('1', '0'): ctl('input', 'pad', N, w)          # down to Quit
        o = p.communicate(timeout=20)[0]; e = end(o)
        ev = [tuple(map(int, x)) for x in re.findall(r'event (\d+) device (\d+) code (\d+)', o) if x[1] in ('255', '3')]
        check('pad, sticks and keys reach the app', 'P4 DevLink' in o and 'buttons 10001 L 1000 -2000 R 3000 -4000 T 65535 7' in o and 'key A 1 mods 0' in o and 'FAIL' not in o, o)
        D, U, KD, KU = 3, 4, 1, 2; want = [(D, 3, 0), (D, 3, 16), (KD, 255, 4), (D, 3, 1), (U, 3, 16), (U, 3, 0), (U, 3, 1), (KD, 255, 0xE1), (KD, 255, 5), (KU, 255, 5), (KU, 255, 0xE1), (KU, 255, 4), (D, 3, 0), (U, 3, 0), (D, 3, 1)]
        check('events in order; what is pressed before the start or over a frozen app never reaches it', ev[:15] == want, (ev, o))
        ms = int((re.search(r'menu_us (\d+)', m) or [0, 9999999])[1]) / 1000
        check(f'HOME opens the menu over the app ({ms:.0f} ms)', running and 'screen menu' in m and '> ' in m and ms < 100, m); check('Quit in the menu ends the app', e.get('code') == 0 and not e['forced'], o); ctl('input', 'pad', N, '0')
        p = ctl('run', A + '/input_test.papp', 5, background=True); time.sleep(0.6 + slow / 2000)
        for u in (0x0B, 0x0C): ctl('input', 'key', u, 1); ctl('input', 'key', u, 0)
        ctl('input', 'mouse', 5, -7, 2, 1); ctl('input', 'mouse', 5, -7, 0, 0); ctl('input', 'pad', N, '200'); ctl('input', 'pad', N, '0'); o = p.communicate()[0]
        check('input_test (P4): typing, mouse, pad', 'typed "hi"' in o and 'mouse click left' in o and 'mouse at (10,-14)' in o and 'mouse wheel +2' in o and 'P4 START down' in o, o)
        p = ctl('run', A + '/hello.papp', 'loop', background=True); time.sleep(0.4 + slow / 2000); ctl('input', 'pad', N, '300'); time.sleep(0.4); alive = p.poll() is None; time.sleep(0.8); m = ctl('screen'); ctl('input', 'pad', N, '0'); ctl('stop', 1500); o = p.communicate(timeout=10)[0]
        check('Select+Start for a second is HOME too', alive and 'screen menu' in m and end(o).get('code') == 7, o); ctl('input', 'pad', N, 'off')

        if a.remote:      # devices the kernel makes up: the whole way from an event device to the app
            p = ctl('run', A + '/selftest.papp', 'pads', 4000, background=True); time.sleep(1.2)
            v = subprocess.Popen(shlex.split(a.remote) + ['/tmp/lx/bin/vpad 6'], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True); ff = v.communicate()[0]; time.sleep(0.3); st = ctl('inputs'); ctl('stop', 1000); o = p.communicate()[0]
            check('Xbox pad: buttons, stick, trigger, d-pad', re.search(r'Microsoft X-Box 360 pad? *\S* 045e:028e buttons 20084 L -32768 0 R 0 0 T 0 65535 \| kind 0 axes 6 of 20 flags 11', o), o)
            check('DualShock: the top button is Y; motion 1 g and 90 degrees/s', re.search(r'Virtual DualShock 054c:9999 buttons 00008 L 0 0 R 0 32767 T 0 0 .* flags 12 \| accel 0 4096 0 gyro 0 0 1440', o), o)
            check('rumble: a buzz when it arrives, then what the app asks', 'rumble on strong 5000 weak 5000 for 120 ms' in ff and 'rumble on strong 8000 weak 8000 for 200 ms' in ff, ff)
            check('keyboard state and events', 'key A 1 mods 2' in o and re.search(r'event 2 device 255 code 4 ', o), o)
            check('unplugging is an event, and the players are gone', len(re.findall(r'event 6 device [0-3] ', o)) >= 2 and 'X-Box 360' not in st and 'DualShock' not in st, (st, o))
            # the first player's pad is unplugged, one is left: it plays on as player 1; one that has played as the second waits 5 s for the first
            for how, want in (('', ['A']), (' plays', ['A'])):
                p = ctl('run', A + '/padshow.papp', background=True); time.sleep(1.2); v = subprocess.Popen(shlex.split(a.remote) + ['/tmp/lx/bin/vpad leave' + how], stdout=subprocess.PIPE, stderr=subprocess.STDOUT); time.sleep(3)
                s0 = ctl('inputs'); time.sleep(6 if how else 0); s1 = ctl('inputs'); ctl('stop', 1000); o = p.communicate()[0]; v.communicate()
                check('the last pad becomes player 1' + (', a second player after 5 s' if how else ''), re.findall(r'pressed (\w+)', o) == want and ('player 2 Virtual' in s0) == bool(how) and 'player 1 Virtual' in s1, (s0, s1, o))
            # a Logitech wheel with its motor: the spring outside apps, a shake when it arrives, what the app asks, and the user's settings again
            p = ctl('run', A + '/selftest.papp', 'pads', 3500, background=True); time.sleep(0.6)
            v = subprocess.Popen(shlex.split(a.remote) + ['/tmp/lx/bin/vpad wheel 7'], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True); time.sleep(5); ctl('stop', 1000); o = p.communicate()[0]; ff = v.communicate()[0]
            check('wheel: steering, pedals, paddle; a gear is not the HOME button', re.search(r'G25 Racing Wheel 046d:c299 buttons 00010 L 32767 0 R 0 0 T 3\d{4} 65535 \| kind 3 axes 4 of 19 flags 21', o), o)
            w = ff.split('\n'); check("wheel: the user's spring, then the app's, then the user's again", [x for x in w if 'spring' in x] == ['spring 16383', 'spring 20000', 'spring 16383'], ff)
            n = [int(x) for x in re.findall(r'^force (-?\d+) type 52 direction 4000', ff, re.M)]
            check('wheel: a shake as it arrives, a steady push, a shake on top of it, and nothing at the end', n[:2] == [10240, -10240] and -12000 in n and 16384 - 12000 in n and -28384 in n and n[-1] == 0 and ff.count('force on') == 1, ff)
            # Settings -> Controller with a real event device; its A and B are pressed the other way round
            for k in [0x29] * 2 + [0x52] * 6 + [0x4F] * 8 + [0x28] + [0x51] * 3 + [0x4F]: ctl('input', 'key', k, 1); ctl('input', 'key', k, 0)
            s0 = ctl('screen'); subprocess.run(shlex.split(a.remote) + ['/tmp/lx/bin/vpad press 304 . 304 . u d l r 305 304 307 308 310 311 2 5 314 315 317 318 . . 305 . 304 .'], stdout=subprocess.PIPE); s1 = ctl('screen')
            f = subprocess.run(shlex.split(a.remote) + ['cat /tmp/lx/sd/config/gamepads_mine.txt; rm -f /tmp/lx/sd/config/gamepads_mine.txt'], stdout=subprocess.PIPE, text=True).stdout
            check('a controller is mapped, and at once works that way', 'screen settings' in s0 and 'screen home' in s1 and '045E:028E  A=B B=A  # Microsoft X-Box 360 pad' in f, (s0, s1, f))

    if part('life'):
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
            n = a.launches // 6; L = f'{a.bin}/lx-ctl'; script = f'''i=0; while [ $i -lt {n} ]; do
    {L} run {A}/hello.papp | grep -q "exit 0 signal 0" || echo BAD; {L} run {A}/hello.papp crash | grep -q "signal 11" || echo BAD; {L} run {A}/hello.papp leak | grep -q "exit 0 signal 0" || echo BAD
    {L} run {A}/audio_test.papp cycles 5 | grep -q "exit 0 signal 0" || echo BAD; {L} run {A}/thread_test.papp leave | grep -q "exit 3" || echo BAD; ({L} run {A}/hello.papp hang | grep -q "forced 1" || echo BAD) & usleep 30000; {L} stop 20 > /dev/null; wait; i=$((i+1)); done'''
            bad = subprocess.run(shlex.split(a.remote) + [script], stdout=subprocess.PIPE, text=True).stdout.count('BAD')
        else:
            for i in range(a.launches // 6):
                bad += run(A + '/audio_test.papp', 'cycles', 5)[1].get('code') != 0
                bad += run(A + '/hello.papp')[1].get('code') != 0; bad += run(A + '/hello.papp', 'crash')[1].get('signal') != 11; bad += run(A + '/hello.papp', 'leak')[1].get('code') != 0
                bad += run(A + '/thread_test.papp', 'leave')[1].get('code') != 3; bad += run(A + '/hello.papp', 'hang', stop=20, after=0.03)[1].get('forced') != 1
        s1 = status(); n = int(s1['launches']) - int(s0['launches'])
        check(f"{n} launches with crash, hang and leak, {bad} wrong; launcher memory {s0['rss_kb']} -> {s1['rss_kb']} KB, descriptors {s0['fds']} -> {s1['fds']}, {(time.time()-t)*1000/max(n,1):.0f} ms each",
              not bad and n >= a.launches // 6 * 6 and int(s1['rss_kb']) - int(s0['rss_kb']) <= 128 and s1['fds'] == s0['fds'] and s1['buffers'] == '0', (s0, s1))
        if core:
            p = ctl('run', A + '/thread_test.papp', 'spin', background=True); time.sleep(0.4); pid = int(status()['pid']); core.kill(); core.wait(); time.sleep(0.2)
            check('the app dies with the launcher', not os.path.exists(f'/proc/{pid}') or open(f'/proc/{pid}/stat').read().split()[2] == 'Z')

    if part('gpu'):
        o, e = run(A + '/gpu_test.papp', timeout=90); print(re.sub('(?m)^', '  | ', o.strip())); check('gpu_test: every promise of the header', e.get('code') == 0 and 'gpu_test: 0 failed' in o, o)
        for kind, mode, box in (('565', 0, (240, 0, 2.25)), ('8888', 1, (320, 60, 2)), ('gl21', 3, (640, 300, 1))):
            p = ctl('run', A + '/gpu_test.papp', 'show', kind, mode, 3, background=True); time.sleep(1.4); s = shot(f'gpu-{kind}'); o = p.communicate()[0]; e = end(o); got = None
            if s:
                x, y, q = box; got = [s[2](int(x + u * q), int(y + v * q)) for u, v in ((16, 16), (100, 2), (624, 464), (240, 240), (320, 240), (400, 240), (100, 100))]
            want = [(255, 255, 0), (255, 255, 255), (255, 0, 255), (255, 0, 0), (0, 255, 0), (0, 0, 255), (0, 0, 128)]
            check(f'a picture by the GPU, {kind}: right way up, right colours, right place', got and all(near(c, w) for c, w in zip(got, want)) and e.get('code') == 0, (got, o))
        def menu(name, *w, after=1.0):
            p = ctl('run', A + '/gpu_test.papp', *w, background=True); time.sleep(after + slow / 2000); ctl('input', 'pad', 4, '1002'); time.sleep(0.6); m = ctl('screen'); f0 = status()['frames']; time.sleep(0.2); f1 = status()['frames']; shot('gpu-menu-' + w[0]); ctl('input', 'pad', 4, '0')
            ms = int((re.search(r'menu_us (\d+)', m) or [0, 9999999])[1]) / 1000; check(f'HOME opens the menu over {name} ({ms:.0f} ms)', 'screen menu' in m and ms < 100 and f0 == f1, m)
            ctl('stop', 1000); return p.communicate(timeout=20)[0]
        o = menu('a GL game', 'show', '565', 0, 30); check('  which leaves when asked', end(o).get('code') == 7 and not end(o)['forced'], o)
        o = menu('a GPU with too much to do', 'busy', 200 if a.remote else 2000); check('  which leaves too', end(o).get('signal') == 0, o)
        o = menu('a GL game that hangs', 'hang'); check('  which is forced out', end(o).get('forced') == 1, o); ctl('input', 'pad', 4, 'off')
        run(A + '/gpu_test.papp', 'start'); s0 = status(); L = f'{a.bin}/lx-ctl -s {sock}'; n = a.launches if a.remote else 20          # killed while the GPU works
        script = f'i=0; while [ $i -lt {n} ]; do ({L} run {A}/gpu_test.papp busy 60 | grep -q "signal 9\\|exit 7" || echo BAD) & sleep 0.$((i % 7 + 1))5; {L} stop 0 > /dev/null; wait $!; i=$((i+1)); done'
        bad = subprocess.run(shlex.split(a.remote) + [script] if a.remote else ['sh', '-c', script], stdout=subprocess.PIPE, text=True).stdout.count('BAD')
        time.sleep(0.1); s1 = status(); o, e = run(A + '/gpu_test.papp', 'start')
        check(f"{n} times killed in the middle of a frame, {bad} wrong; launcher memory {s0['rss_kb']} -> {s1['rss_kb']} KB, descriptors {s0['fds']} -> {s1['fds']}; then it still draws", not bad and s1['buffers'] == '0' and s1['fds'] == s0['fds'] and int(s1['rss_kb']) - int(s0['rss_kb']) <= 128 and e.get('code') == 0, (s0, s1, o))
        check(f"from start to the end of the second picture: {e.get('ms')} ms", e.get('ms', 9999) < 1000, o)

    if part('gpu'):                                              # the e3d engine: its picture by the GPU beside its own by the CPU
        o, e = run(A + '/e3d_test.papp', 1, timeout=60)
        if 'cannot open' in o or e.get('code') == 124: print('SKIP the e3d engine: its repository was not there when the apps were built')
        else:
            print(re.sub('(?m)^', '  | ', o.strip())); check('e3d: the GPU draws the same picture as the CPU', e.get('code') == 0 and 'e3d_test: 0 failed' in o, o)
            o, e = run(A + '/e3d_test.papp', timeout=60); check('e3d: also at the size the board gets', e.get('code') == 0 and 'e3d_test: 0 failed' in o, o)
            if a.remote:
                o, e = run(A + '/e3d_test.papp', 'speed', 3, 6, timeout=60); f = re.search(r'([0-9.]+) fps', o); check(f"e3d: 7272 triangles, 1200x720: {f and f[1]} fps", f and float(f[1]) > 58, o)

    if part('gpu'):                                              # Space Karting HD: both tracks, in the middle of a race
        for tr in 0, 1:
            o, e = run(A + '/spacekarting_hd.papp', 'auto', 'skip', 20, 'track', tr, 'secs', 3, 'nosound', timeout=60); n = [int(x) for x in re.findall(r'(\d+) triangles, \d+ calls', o)]
            check(f'Space Karting HD, track {tr}: {n[-1] if n else 0} triangles a picture, no more than the board can draw', e.get('code') == 0 and n and 10000 < max(n) < 72000 and 'shader:' not in o, o)

    if part('gpu'):                                              # Dustline HD: its three stages, one of them to the end of the race
        for st in 0, 1, 2:
            o, e = run(A + '/dustline_hd.papp', 'auto', 'stage', st, *(('laps', 1, 'skip', 92) if st == 2 else ('skip', 12)), 'secs', 3, 'nosound', timeout=60); n = [int(x) for x in re.findall(r'(\d+) triangles, \d+ calls', o)]
            check(f'Dustline HD, stage {st}: {n[-1] if n else 0} triangles a picture, no more than the board can draw', e.get('code') == 0 and n and 8000 < max(n) < 60000 and 'shader:' not in o, o)
            if st == 2: check('Dustline HD: the race is driven to its end', 'finished in' in o, o)
        for g, how in (('dustline_hd', ('stage', 1)), ('spacekarting_hd', ()), ('gorgewing_hd', ()), ('skyrift_hd', ())):
            o, e = run(A + f'/{g}.papp', 'auto', *how, 'size', 1080, 'secs', 2, 'nosound', timeout=90); check(f'{g}: the whole screen, 1920x1080', e.get('code') == 0 and '1920x1080' in o, (o[-300:], e))
        o, e = run(A + '/dustline_hd.papp', 'auto', 'stage', 1, 'size', 768, 'skip', 5, 'secs', 2, 'nosound', timeout=60); check('Dustline HD: more points, 1024x768', e.get('code') == 0 and '1024x768' in o and 'pictures/s' in o and 'shader:' not in o, o)
        o, e = run(A + '/spacekarting_hd.papp', 'auto', 'size', 768, 'skip', 5, 'secs', 2, 'nosound', timeout=60); check('Space Karting HD: more points, 1024x768', e.get('code') == 0 and '1024x768' in o and 'pictures/s' in o and 'shader:' not in o, o)
        o, e = run(A + '/gorgewing_hd.papp', 'auto', 'size', 768, 'skip', 5, 'secs', 2, 'nosound', timeout=60); check('Gorgewing HD: more points, 1024x768', e.get('code') == 0 and '1024x768' in o and 'pictures/s' in o and 'shader:' not in o, o)

    if part('gpu'):                                              # Gorgewing HD: by day and in the evening; the computer flies until the game is over
        for how in ('god', 'skip', 45), ('evening', 'skip', 20), ('seed', 9, 'skip', 72):
            o, e = run(A + '/gorgewing_hd.papp', 'auto', *how, 'log', 'secs', 5, 'nosound', timeout=60); n = [int(x) for x in re.findall(r'(\d+) triangles, \d+ calls', o)]; km = [float(x) for x in re.findall(r'([0-9.]+) km, state', o)]
            check(f"Gorgewing HD, {how[0]}: {n[-1] if n else 0} triangles a picture, no more than the board can draw; {km[-1] if km else 0} km flown", e.get('code') == 0 and n and 10000 < max(n) < 60000 and km and max(km) > 0.1 and 'shader:' not in o, o)

    if part('gpu'):                                              # Skyrift HD: both courses, one of them to the end of the race, and more points
        for how in ('track', 0, 'class', 2, 'skip', 12, 'secs', 5), ('track', 1, 'class', 3, 'laps', 1, 'skip', 24, 'secs', 12), ('track', 1, 'size', 768, 'skip', 5, 'secs', 2):
            o, e = run(A + '/skyrift_hd.papp', 'auto', *how, 'seed', 5, 'nosound', timeout=60); n = [int(x) for x in re.findall(r'(\d+) triangles, \d+ calls', o)]
            check(f"Skyrift HD, {' '.join(map(str, how[:4]))}: {n[-1] if n else 0} triangles a picture, no more than the board can draw", e.get('code') == 0 and n and 10000 < max(n) < 62000 and 'shader:' not in o and ('size' not in how or '1024x768' in o), o)
            if 'laps' in how: check('Skyrift HD: the race is flown to its end', 'race over: ' in o, o)

    if part('doom') and (a.remote or a.sd):
        # -- Doom from the P4 source, played with the pad: menu, new game, save, walk, load --
        files = lambda c: subprocess.run(shlex.split(a.remote) + [c.replace('SD', '/tmp/lx/sd')] if a.remote else ['sh', '-c', c.replace('SD', shlex.quote(a.sd))], stdout=subprocess.PIPE, text=True).stdout
        files('rm -f SD/saves/doom/sav*'); U, D, OK, MENU = '10000', '20000', '1', '4'; N = 1
        def press(*bs):
            L = f'{a.bin}/lx-ctl -s {sock} input pad {N}'; c = ''.join(f'{L} {b}; sleep 0.1; {L} 0; sleep 0.2; ' for b in bs)
            subprocess.run(shlex.split(a.remote) + [c] if a.remote else ['sh', '-c', c], stdout=subprocess.DEVNULL)      # one SSH call: in time before the demo starts
        def grid(s): return [s[2](x, y) for x in range(160, 1760, 80) for y in range(120, 860, 40) if not 700 < x < 1220]     # the view, without the gun
        def same(p, q): return sum(near(x, y) for x, y in zip(p, q)) / len(p)
        p = ctl('run', A + '/doom.papp', background=True); time.sleep(1.5); title = shot('doom-title', lambda: press(MENU, OK, OK, OK)); r = '/tmp/doom.wav' if a.remote else keep + '/doom.wav'
        ctl('record', r, 2); d = subprocess.run(shlex.split(a.remote) + ['cat ' + r], stdout=subprocess.PIPE).stdout if a.remote else open(r, 'rb').read()
        w = struct.unpack(f'<{(len(d) - 44) // 2}h', d[44:]); rms = math.sqrt(sum(v * v for v in w) / max(len(w), 1)) / 32768
        game = shot('doom-game')
        f0, t0 = int(status().get('frames', 0)), time.time(); time.sleep(3); fps = (int(status().get('frames', 0)) - f0) / (time.time() - t0)
        press(MENU, D, D, D, OK, OK, OK); time.sleep(0.6); saved = shot('doom-saved'); ctl('input', 'pad', N, U); time.sleep(1.2); ctl('input', 'pad', N, '0'); walked = shot('doom-walked')
        press(MENU, U, OK, OK); time.sleep(1.2); loaded = shot('doom-loaded'); size = files('cat SD/saves/doom/sav0-0.dsg | wc -c').strip()
        st = status(); cpu = files(f"cat /proc/{st.get('pid')}/stat").rsplit(')')[-1].split(); ctl('stop', 3000); o = p.communicate(timeout=20)[0]; e = end(o); ctl('input', 'pad', N, 'off')
        g = [grid(x) for x in (title, game, saved, walked, loaded)] if all((title, game, saved, walked, loaded)) else None
        check(f'Doom (P4): music plays in the level (level {rms:.3f}), sound lost {st.get("lost")} times', rms > 0.01, o)
        check(f'Doom (P4): a new game starts, {fps:.1f} pictures a second', bool(g) and same(g[0], g[1]) < 0.3 and fps > 33 and 'skill=2 ep=1 map=1' in o, o)
        q = [same(g[2], g[3]), same(g[2], g[4])] if g else [1, 0]
        check(f'Doom (P4): save, walk away ({q[0]:.0%} alike), load ({q[1]:.0%} alike)', q[0] < 0.6 and q[1] > 0.85 and int(size or 0) > 10000, (size, o))
        load = (int(cpu[11]) + int(cpu[12])) * 1000 / max(e.get('ms', 1), 1) if len(cpu) > 12 else 100
        check(f'Doom (P4): takes {load:.0f}% of a core', load < 60, cpu)
        check(f'Doom (P4): ends when asked; launcher {st.get("rss_kb")} KB', e.get('code') == 0 and not e['forced'], o)
finally:
    if core: core.poll() is None and (ctl('quit'), core.wait(5))
if core: print(open(tmp + '/core.log').read()[-3000:])
print(f'{len(failed)} failed' + (': ' + '; '.join(failed) if failed else '')); sys.exit(bool(failed))
