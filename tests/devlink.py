#!/usr/bin/env python3
"""lx-devlink and papp_dev.py, over a real connection.
  devlink.py --bin DIR --apps DIR --sd EMPTY-DIR            starts lx-core without a screen, and lx-devlink, on this computer
  devlink.py --host ADDRESS --pin PIN --apps DIR            against a board (tests/board/run.sh does it)"""
import argparse, os, re, socket, struct, subprocess, sys, tempfile, time, zlib
H = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, H + '/../sdk/tools'); TOOL = H + '/../sdk/tools/papp_dev.py'
import papp_dev as P
ap = argparse.ArgumentParser(); ap.add_argument('--bin'); ap.add_argument('--apps'); ap.add_argument('--sd'); ap.add_argument('--host'); ap.add_argument('--pin')
a = ap.parse_args(); tmp = tempfile.mkdtemp(); failed = []; proc = None; port = 3234; A = a.apps
def check(name, ok, detail=''):
    print(('PASS ' if ok else 'FAIL ') + name + ('' if ok else '\n' + str(detail)), flush=True)
    if not ok: failed.append(name)
if not a.host:
    os.makedirs(a.sd, exist_ok=True); a.host = '127.0.0.1'; s = socket.socket(); s.bind(('127.0.0.1', 0)); port = s.getsockname()[1]; s.close()
    sock = tmp + '/s'
    sh = f'"{a.bin}/lx-core" --headless --no-cgroup --run "{a.bin}/lx-run" --socket {sock} --maps "{H}/../core" --profile "{H}/../boards/rock2f.toml" 2> {tmp}/core.log & ' \
         f'exec "{a.bin}/lx-devlink" --bind 127.0.0.1 --port {port} --socket {sock} --pin-file {tmp}/devlink/pin 2> {tmp}/devlink.log'
    proc = subprocess.Popen(['unshare', '-rm', 'sh', H + '/with-sd.sh', a.sd, 'sh', '-c', sh], env={**os.environ, 'SDROOT': '/tmp/sdroot-devlink'})
    for _ in range(200):
        try: a.pin = open(tmp + '/devlink/pin').read().strip(); socket.create_connection((a.host, port), 1).close(); break
        except OSError: time.sleep(0.02)
    check('it makes a PIN that only root can read', len(a.pin or '') == 6 and os.stat(tmp + '/devlink/pin').st_mode & 0o777 == 0o600)
    time.sleep(0.3)
def dev(*w, timeout=60, host=True):
    p = subprocess.run([sys.executable, TOOL, '--host', a.host, '--tcp-port', str(port), *w], env={**os.environ, 'PAPP_DEVLINK_TOKEN': a.pin}, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding='utf-8', errors='replace', timeout=timeout)
    return p.returncode, p.stdout
def refused(f, *w):
    try: f(*w); return ''
    except P.DevLinkError as e: return str(e)
def raw(data, wait=2):
    s = socket.create_connection((a.host, port), 5); s.settimeout(wait); s.sendall(data); out = b''
    try:
        while True:
            b = s.recv(65536)
            if not b: return out, True
            out += b
    except ConnectionError: return out, True
    except socket.timeout: return out, False
    finally: s.close()
def frame(t, p=b'', seq=1): b = P.HDR.pack(t, 0, seq, len(p)) + p; return P.SOF + b + struct.pack('<I', zlib.crc32(b))
try:
    # who gets in
    wrong = '%06d' % ((int(a.pin) + 1) % 1000000)
    check('a wrong PIN is refused', refused(P.DevLink, a.host, wrong, port) == 'wrong PIN')
    o, closed = raw(frame(P.LS, b'/sd')); check('nothing without the PIN', closed and b'PIN first' in o and b'"n"' not in o, o)
    check('something else on the port is thrown out', raw(b'GET / HTTP/1.1\r\nHost: x\r\n\r\n')[1])
    check('a frame that is too large, too', raw(P.SOF + P.HDR.pack(P.AUTH, 0, 1, 1 << 30))[1])
    logs, evs = [], []
    d = P.DevLink(a.host, a.pin, port, lambda app, t: logs.append(t), evs.append)
    check('the right PIN gets in, and clears the count of wrong ones', d.request(P.PING) == b'pong')
    i = d.json(P.INFO); check('info', i['launcher'] == 'sbc' and i['display_w'] >= 640 and i['arch'] in ('arm64', 'x86_64') and i['sd'], i)

    # files
    data = os.urandom(3_000_001); t = time.time(); d.put_bytes(data, '/sd/devlink-test/a/big.bin'); t1 = time.time(); back = d.get('/sd/devlink-test/a/big.bin')
    check('3 MB there and back, folders made on the way', back == data)
    print(f'     {3 / (t1 - t):.1f} MB/s to it, {3 / (time.time() - t1):.1f} MB/s back')
    d.put_bytes(b'', '/sd/devlink-test/empty'); check('an empty file', d.get('/sd/devlink-test/empty') == b'' and d.json(P.STAT, b'/sd/devlink-test/empty')['s'] == 0)
    d.put_bytes(b'x', '/sd/devlink-test/a/\u05d0 "b".txt'); check('names with any letters', {e['n'] for e in d.ls('/sd/devlink-test/a')[0]} == {'big.bin', '\u05d0 "b".txt'}, d.ls('/sd/devlink-test/a'))
    d.request(P.PUT_BEGIN, struct.pack('<II', 4, 1) + b'/sd/devlink-test/a/big.bin\0'); d.request(P.PUT_DATA, b'abcd')
    check('damaged data is refused, the old file stays', 'verify failed' in refused(d.request, P.PUT_END) and d.get('/sd/devlink-test/a/big.bin') == data and len(d.ls('/sd/devlink-test/a')[0]) == 2)
    d.request(P.PUT_BEGIN, struct.pack('<II', 2, 1) + b'/sd/devlink-test/x\0'); check('more than announced', 'too much' in refused(d.request, P.PUT_DATA, b'abc'))
    d2 = P.DevLink(a.host, a.pin, port); d2.request(P.PUT_BEGIN, struct.pack('<II', 9, 1) + b'/sd/devlink-test/half\0'); d2.close(); time.sleep(0.3)
    check('a broken-off upload leaves nothing', {e['n'] for e in d.ls('/sd/devlink-test')[0]} == {'a', 'empty'}, d.ls('/sd/devlink-test'))
    d.request(P.RENAME, b'/sd/devlink-test/empty\0/sd/devlink-test/e2'); d.request(P.RM, b'/sd/devlink-test/e2')
    check('a folder with something in it is not removed', refused(d.request, P.RM, b'/sd/devlink-test/a') != '')
    for p in ('/etc/passwd', '/sd/../etc/passwd', '/sdx', 'sd/x', '/sd/devlink-test/..', '/data/devlink/pin', '/usbx/a', ''):
        for t in (P.STAT, P.MKDIR, P.RM):
            if not refused(d.request, t, p.encode()): check(f'refuses {p!r}', False)
        if not refused(d.get, p) or not refused(d.put_bytes, b'x', p) or not refused(d.run, p): check(f'refuses {p!r}', False)
    check('only /sd and /usb can be reached', not any('refuses' in f for f in failed))
    if a.sd:
        for l, to in (('l1', '/etc'), ('l2', '/etc/passwd')): os.path.lexists(f'{a.sd}/devlink-test/{l}') or os.symlink(to, f'{a.sd}/devlink-test/{l}')
        check('not through a link either', all('link' in refused(d.get, '/sd/devlink-test/' + p) for p in ('l1/passwd', 'l2')) and 'link' in refused(d.put_bytes, b'x', '/sd/devlink-test/l1/x') and not os.path.exists('/etc/x'))
        for l in ('l1', 'l2'): os.unlink(f'{a.sd}/devlink-test/{l}')

    # apps
    c, o = dev('deploy', A + '/hello.papp', '--', 'one two', 'three'); check('deploy: runs, shows its log, returns its code', c == 0 and 'argv[1] = one two' in o and 'argv[2] = three' in o and 'app ended: code 0' in o, o)
    c, o = dev('deploy', A + '/libc_test.papp'); check('libc_test (P4): the C library, and files in a folder of its own', c == 0 and 'PASSED: 0' in o, o)
    c, o = dev('deploy', '--timeout', '1', A + '/hello.papp', '--', 'loop'); check('deploy: stops what does not end: 124', c == 124, o)
    c, o = dev('deploy', A + '/hello.papp', '--', 'crash'); check('deploy: a crash, with the function it was in', c == 1 and 'signal 11' in o and re.search(r'hello\.papp \+ 0x\w+ +\w*main', o), o)
    c, o = dev('crash', '--elf', A + '/hello.elf'); check('crash tells it again', 'signal 11' in o and 'main' in o, o)
    time.sleep(0.3); check('and it is kept on the card', b'CRASH signal SEGV' in d.get('/sd/crash_reports/hello.papp.txt'))
    dev('crash-clear'); check('until it is cleared', 'no crash' in dev('crash')[1])
    c, o = dev('deploy', A + '/plain.papp'); check('deploy: refuses a file that is no app, before sending it', c == 125 and 'papp_module' in o and not any(e['n'] == 'plain' for e in d.ls('/sd/apps')[0]), o)
    c, o = dev('run', '/sd/apps/nothere.papp'); time.sleep(0.5); check('a missing app is reported', any(e['path'].endswith('nothere.papp') and e['code'] for e in evs), (c, o, evs))
    check('other clients hear every app too', any('one two' in l for l in logs) and sum(e['ev'] == 'app_exit' for e in evs) >= 4, evs)

    # screen and buttons
    d.run('/sd/apps/hello/hello.papp', ['loop']); check('a second app is refused while one runs', refused(d.run, '/sd/apps/hello/hello.papp') != ''); P.stop_and_wait(d)
    d.put(A + '/gfx_demo.papp', '/sd/apps/gfx_demo/gfx_demo.papp', False); d.run('/sd/apps/gfx_demo/gfx_demo.papp', ['320', '240', 'fit', '8']); time.sleep(1)
    c, o = dev('frames', '--seconds', '2'); m = re.search(r'([\d.]+) frames/s.* ([\d.]+) ms from', o); check('frames: rate and delay', m and 20 < float(m[1]) < 130 and 0 < float(m[2]) < 60, o); print('     ' + o.strip())
    f = tmp + '/s.png'; c, o = dev('shot', f); b = open(f, 'rb').read() if c == 0 else b''; w, h = struct.unpack('>II', b[16:24]) if b else (0, 0)
    n = struct.unpack('>I', b[33:37])[0] if b else 0; px = zlib.decompress(b[41:41 + n]) if b else b''
    check('shot: the whole screen, with the app on it', (w, h) == (i['display_w'], i['display_h']) and len(px) == h * (1 + 3 * w) and len(set(px)) > 8, o); P.stop_and_wait(d)
    c, o = dev('deploy', '--timeout', '15', '--inject', '700:pad:A+START', '--inject', '1100:text:Hi!', '--inject', '1700:mouse:30,10,1,LEFT', A + '/input_test.papp', '--', '3')
    check('deploy --inject: pad, text and mouse arrive', 0 < c < 124 and 'typed "Hi!"' in o and re.search(r'P1 A down', o) and re.search(r'P1 START up', o) and 'click left' in o, o)

    # several at once, and leaving
    more = [P.DevLink(a.host, a.pin, port) for _ in range(3)]; check('four clients', all(x.request(P.PING) == b'pong' for x in more)); check('a fifth is turned away', refused(P.DevLink, a.host, a.pin, port) != '')
    for x in more: x.close()
    for p in ('a/big.bin', 'a/\u05d0 "b".txt', 'a', ''): d.request(P.RM, ('/sd/devlink-test/' + p).encode())
    for n in ('hello', 'gfx_demo', 'input_test', 'libc_test'): d.request(P.RM, f'/sd/apps/{n}/{n}.papp'.encode()); d.request(P.RM, f'/sd/apps/{n}'.encode())
    d.request(P.RM, b'/sd/crash_reports/hello.papp.txt')
    d.request(P.RM, b'/sd/data/test.libc')
    s = d.json(P.STATUS); check('idle in the end', s['state'] == 'idle' and s['app'] is None, s)
    if proc:                                                   # last: afterwards nobody gets in
        s = socket.create_connection((a.host, port)); t = time.time(); s.settimeout(15); r = s.recv(1); check('a silent client is dropped after 10 s', r == b'' and 9 < time.time() - t < 12)
        for _ in range(5): refused(P.DevLink, a.host, wrong, port)
        check('five wrong PINs: also the right one has to wait', refused(P.DevLink, a.host, a.pin, port) != '' and d.request(P.PING) == b'pong')
    d.close()
finally:
    if proc:
        subprocess.run([a.bin + '/lx-ctl', '-s', sock, 'quit'], stdout=subprocess.DEVNULL); proc.terminate(); proc.wait()
        if failed: print(open(tmp + '/devlink.log').read()[-1500:], open(tmp + '/core.log').read()[-1500:])
print(f'{len(failed)} failed'); sys.exit(bool(failed))
