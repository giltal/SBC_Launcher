"""The Store, against a server on this computer and a key made for the test. python3 tests/ui_store.py --bin build/pc --apps build/apps-pc"""
import http.server, json, ssl, threading
import uikit
from uikit import *
sys.path.insert(0, here + '/../sdk/tools')
import papp_check, store

def png_of(r, g, b, n=64):
    raw = b''.join(b'\0' + bytes((r, g, b)) * n for _ in range(n)); c = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
    return b'\x89PNG\r\n\x1a\n' + c(b'IHDR', struct.pack('>IIBBBBB', n, n, 8, 2, 0, 0, 0)) + c(b'IDAT', zlib.compress(raw)) + c(b'IEND', b'')
def app(name, src, version=None, id_=None, icon=None, pad_mb=0, hidden=False):          # an app as papp_build.py leaves it; other versions and ids are written into the file
    d = f'{tmp}/built{len(os.listdir(tmp))}/{name}'; os.makedirs(d); b = bytearray(open(f'{a.apps}/{src}.papp', 'rb').read()); at = b.index(b'MANF')
    if id_: b[at + 8:at + 40] = id_.encode().ljust(32, b'\0'); b[at + 40:at + 72] = name.title().encode().ljust(32, b'\0')
    if not hidden: b[at + 92] &= ~2
    if version: b[at + 72:at + 88] = version.encode().ljust(16, b'\0')
    open(f'{d}/{name}.papp', 'wb').write(bytes(b) + os.urandom(1 << 20) * pad_mb)
    if icon: open(f'{d}/icon.png', 'wb').write(icon)
    return f'{d}/{name}.papp'
info = {k: dict(category=c, text=t, license='MIT', source='https://example.com/' + k) for k, c, t in (('demo.hello', 'tools', 'Says hello.'), ('demo.big', 'games', 'A large one.'), ('demo.gfx', 'games', 'Shows colours.'), ('test.ui', 'tools', 'For tests.'), ('game.gm', 'games', 'A game.'))}
json.dump(info, open(tmp + '/apps.json', 'w')); keyfile = tmp + '/key.pem'; public = store.key_new(keyfile, 'test only'); other = store.key_new(tmp + '/other.pem', 'x')
now = int(time.time()); made = 0
def make(*files, key=keyfile, word='test only', at=0, edit=None, previous=None):
    global made, root; made += 1; out = f'{tmp}/list{made}'; store.make(out, files, tmp + '/apps.json', previous, now + (at or made))
    if edit: b = open(out + '/list.txt').read(); open(out + '/list.txt', 'w').write(edit(b))
    store.sign(out, key, word); root = out; return out

# -- the tool --
check('the public half is beside the key', open(keyfile + '.pub').read() == f'key {public}\n' and b'ENCRYPTED' in open(keyfile, 'rb').read())
def refuses(what, f, *w, **k):
    try: f(*w, **k)
    except store.StoreError as e: check('store.py refuses: ' + what, True); return str(e)
    check('store.py refuses: ' + what, False)
hello = app('hello', 'hello', '1.9.0', icon=png_of(200, 30, 30)); big = app('big', 'hello', '1.0.0', 'demo.big', png_of(30, 200, 30), 24); gfx = app('gfx_demo', 'gfx_demo'); uit = app('uitest', 'uitest')
first = make(hello, big, gfx, uit); apps, files = store.look(first, public)
check('store.py makes and signs a list, and finds it right', len(apps) == 4 and len(files) == 5, (apps, files))
refuses('a wrong signature', store.look, first, other); refuses('a wrong password', store.sign, first, keyfile, 'wrong'); refuses('an app that store/apps.json does not know', store.make, tmp + '/no', [f'{a.apps}/selftest.papp'], tmp + '/apps.json')
refuses('an app that moves to another folder', store.make, tmp + '/no', [app('hello-1.9.1', 'hello', '1.9.1')], tmp + '/apps.json', first + '/apps.lxs', now + 99)
refuses('an app that loses its picture', store.make, tmp + '/no', [app('hello', 'hello', '1.9.1', icon=None)], tmp + '/apps.json', first + '/apps.lxs', now + 99)
store.make_kept(tmp + '/kept', [app('hello', 'hello', '1.9.1', icon=png_of(200, 30, 30))], tmp + '/apps.json', first + '/apps.lxs', now + 99); store.sign(tmp + '/kept', keyfile, 'test only'); kept, _ = store.look(tmp + '/kept', public)
check('--keep: the other apps stay as they were, with folder and picture', set(kept) == set(apps) and all(kept[i]['dir'] == apps[i]['dir'] and ('icon' in kept[i]) == ('icon' in apps[i]) and (kept[i].get('arm64'), kept[i].get('x86_64')) == (apps[i].get('arm64'), apps[i].get('x86_64')) for i in apps if apps[i]['dir'] != 'hello') and kept[[i for i in apps if apps[i]['dir'] == 'hello'][0]]['version'] == '1.9.1', (kept, apps))
refuses('a changed app with the same version', store.make, tmp + '/no', [app('hello', 'hello', '1.9.0', icon=None, pad_mb=1)], tmp + '/apps.json', first + '/apps.lxs', now + 99); refuses('a clock that runs behind', store.make, tmp + '/no', [hello], tmp + '/apps.json', first + '/apps.lxs', now - 5)
b = open(first + '/' + files[1], 'r+b'); b.seek(50); was = b.read(1); b.seek(50); b.write(b'\xff'); b.close(); refuses('a damaged file', store.look, first); path = app('hello', 'hello', '1.9.1'); open(path, 'ab').write(b'\0/home/somebody/src/x.c\0'); refuses('a folder name of the PC it was built on', store.make, tmp + '/no', [path], tmp + '/apps.json'); refuses('a developer app', store.make, tmp + '/no', [app('hello', 'hello', hidden=True)], tmp + '/apps.json'); b = open(first + '/' + files[1], 'r+b'); b.seek(50); b.write(was); b.close()
calls = []
def gh(w, **k): calls.append(w); return subprocess.CompletedProcess(w, 0, json.dumps({'assets': [{'name': files[1]}]}), '')
store.publish(first, False, gh); check('publish without --yes only looks', [c[2] for c in calls] == ['view'], calls); store.publish(first, True, gh); up = [c for c in calls if c[2] == 'upload']; check('the release says licence and source of each app', calls[-1][2] == 'edit' and all(x['license'] in calls[-1][-1] and x['source'] in calls[-1][-1] for x in apps.values()), calls[-1])
check('publish: what is missing first, the list last', len(up) == 2 and len(up[0]) == 6 + 4 and up[1][-1].endswith('apps.lxs') and not any(files[1] in x for x in up[0]), up)
offers = dict(re.findall(r'([A-Z]+)(\d+)', re.search('^offers (.*)$', open(here + '/../store/store.conf').read(), re.M).group(1))); check('store.conf offers what papp_check.py says', {k: int(v) for k, v in offers.items()} == papp_check.OFFERED, offers)

# -- the server --
how = {}; asked = []
class Server(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'
    def log_message(self, *w): pass
    def do_GET(self):
        n = self.path.rsplit('/', 1)[1]; asked.append(n); f = root + '/' + n; h = next((v for k, v in how.items() if k in n), None)
        if self.path.startswith('/go/'): self.send_response(302); self.send_header('Location', '/files/' + n); self.send_header('Content-Length', '0'); self.end_headers(); return      # as GitHub does
        if h == 404 or not os.path.exists(f): self.send_response(404); self.send_header('Content-Length', '0'); self.end_headers(); return
        d = open(f, 'rb').read(); full = len(d)
        if h == 'login': d = b'<html>Please sign in</html>'; full = len(d)
        if h == 'bent': d = d[:100] + bytes([d[100] ^ 1]) + d[101:]
        if h == 'long': d += b'x' * 100; full += 100
        self.send_response(200); self.send_header('Content-Length', str(full)); self.end_headers()
        try:
            if h == 'cut': self.wfile.write(d[:len(d) // 2]); self.wfile.flush(); self.connection.shutdown(2); self.close_connection = True; return
            for i in range(0, len(d), 1 << 18):
                self.wfile.write(d[i:i + (1 << 18)])
                if h == 'slow': time.sleep(0.03)
        except OSError: self.close_connection = True
web = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Server); threading.Thread(target=web.serve_forever, daemon=True).start()
def conf(text, server=web, scheme='http'): open(data + '/store.conf', 'w').write(f'url {scheme}://127.0.0.1:{server.server_port}/go/apps.lxs\noffers {" ".join(k + v for k, v in offers.items())}\n{text}\n')
def says(t, s=6): return wait(lambda: t in screen(), s)
def again(): go('Try again', 'DOWN'); pad('A'); time.sleep(0.1)
def bad(name, text): again(); check(name, says(text) and 'Hello' not in screen())
have = lambda: re.search(rb'MANF.{68}([0-9.]+)', open(sd + '/apps/hello/hello.papp', 'rb').read(), re.S).group(1).decode()
helper = lambda: subprocess.run(['pgrep', '-P', str(uikit.core.pid), 'lx-store'], stdout=subprocess.PIPE).stdout
try:
    check('the image has a key and a spare, not the same', len(set(re.findall('^key [A-Za-z0-9+/]{43}=$', open(here + '/../store/store.conf').read(), re.M))) == 2)
    conf(''); start(); go('Store'); pad('A'); check('without a key: not open yet', where() == 'store' and says('not open yet')); check('and nothing was asked for', not asked, asked)
    conf('key ' + public); how['.lxs'] = 404; bad('no list there', 'error 404'); how['.lxs'] = 'login'; bad('a page to sign in, in place of the list', 'not the Store'); how['.lxs'] = 'cut'; bad('the list comes half', 'was lost'); how['.lxs'] = 'bent'; bad('one bit of the list is different', 'not signed'); how.clear()
    good = root; make(hello, key=tmp + '/other.pem', word='x'); bad('a list signed by somebody else', 'not signed'); root = good
    conf('key ' + other + '\nkey ' + public); again(); check('the second key of the board is right too', says('Hello') and says('4 apps for this board')); shot('store')
    check('by category, with sizes', [x for x in re.findall(r'^(?:> )?(All|Games|Tools|Big|Gfx demo|Hello|UI test)$', screen(), re.M)] == ['All', 'Games', 'Tools', 'Big', 'Gfx demo', 'Hello', 'UI test'] and '25.' in screen(), screen()); check('the ring is on the first app', ring() == '' or 'Big' in screen())
    s = shot('store-icons'); X = 1920 / 1280; p = s[2](int(88 * X), int(200 * X)); check('its icon is there', p[1] > 150 and p[0] < 80, p)
    pad('R1'); check('R1: the next category', 'Gfx demo' in screen() and 'Hello' not in screen()); pad('R1'); check('and the next', 'Hello' in screen() and 'Gfx demo' not in screen())
    pad('A'); check('the page of an app', where() == 'box' and 'Says hello' in screen() and 'Version 1.9.0' in screen()); shot('store-page'); how['hello'] = 'bent'; pad('A'); check('a damaged app is not installed', says('is damaged') and not os.path.exists(sd + '/apps/hello'), os.listdir(sd + '/apps'))
    how['hello'] = 'long'; pad('A', 'A'); check('nor one that goes on and on', says('larger than') and not os.path.exists(sd + '/apps/hello')); how['hello'] = 'cut'; pad('A', 'A'); check('nor half of one', says('was lost') and not os.path.exists(sd + '/apps/hello')); how['hello'] = 404; pad('A', 'A'); check('nor one that is gone', says('error 404')); how.clear()
    check('nothing is left of them', os.listdir(sd + '/apps') == [], os.listdir(sd + '/apps')); os.makedirs(sd + '/apps/hello/mine'); pad('A', 'A'); check('a folder of the user with that name is kept', says('something else') and os.path.isdir(sd + '/apps/hello/mine')); shutil.rmtree(sd + '/apps/hello')
    pad('A', 'A'); check('it is installed', says('Hello 1.9.0 is installed') and not pad('A') and 'Install\n' not in screen() + '\n' and wait(lambda: ring() == 'Start') and not pad('B') and have() == '1.9.0' and os.path.exists(sd + '/apps/hello/icon.png') and sorted(os.listdir(sd + '/apps')) == ['hello'], os.listdir(sd + '/apps')); check('and the list says so', wait(lambda: re.search('^Installed$', screen(), re.M)))
    pad('A'); check('now it can be started', ring() == 'Start'); pad('A'); check('it runs', wait(lambda: 'app: bye' in open(tmp + '/log').read())); p = subprocess.Popen([a.bin + '/lx-ctl', '-s', tmp + '/s', 'run', a.apps + '/gfx_demo.papp'], stdout=subprocess.DEVNULL); check('while an app runs there is no lx-store', wait(running) and wait(lambda: not helper())); ctl('stop'); p.wait(10); check('and the Store comes back, at the same app', wait(lambda: where() == 'store') and says('Installed')); pad('A'); check('the ring is where it was', 'Says hello' in screen()); pad('B')
    pad('L1', 'L1'); how['big'] = 'slow'; pad('A', 'A'); check('a large one: how far it is', wait(lambda: re.search(r'^[1-9]\d?%$', screen(), re.M))); shot('store-busy'); pad('A'); check('it can be stopped', 'Stop' in screen()); pad('A'); check('and leaves nothing', says('Stopped') and sorted(os.listdir(sd + '/apps')) == ['hello'], os.listdir(sd + '/apps'))
    pad('A', 'A'); wait(lambda: '%' in screen()); pad('B'); check('it goes on while the home screen is shown', where() == 'home' and wait(lambda: 'folder Games' in screen(), 15) and not os.path.exists(sd + '/apps/.store')); check('a game goes into Games by its category too', len(os.listdir(sd + '/apps/Games')) == 1 and sorted(os.listdir(sd + '/apps')) == ['Games', 'hello'], os.listdir(sd + '/apps')); check('then lx-store ends', wait(lambda: not helper())); how.clear()
    make(app('hello', 'hello', '1.10.0', icon=png_of(30, 30, 200)), big, gfx, uit, previous=first + '/apps.lxs', at=50); open(sd + '/apps/hello/save.dat', 'w').write('mine'); os.makedirs(sd + '/apps/tools'); os.rename(sd + '/apps/hello', sd + '/apps/tools/my hello'); os.rename(sd + '/apps/tools/my hello/hello.papp', sd + '/apps/tools/my hello/h.papp')
    wait(lambda: 'tools' in screen()); go('Store'); pad('A'); check('an update: 1.10 is newer than 1.9', says('Update')); pad('B'); check('the tile of the Store tells how many', '(1)' in screen() and ring() == 'Store'); shot('home-badge'); pad('A'); says('Update'); pad('L1'); check('a tab for updates', 'Hello' in screen() and 'Big' not in screen()); shot('store-update'); pad('A'); check('both versions are told', 'On the card: 1.9.0' in screen()); pad('A'); d = sd + '/apps/tools/my hello'
    check('it takes the old one\'s place, wherever that is', says('1.10.0 is installed') and not pad('A') and ring() == 'Start' and not pad('B') and b'1.10.0' in open(d + '/h.papp', 'rb').read() and sorted(os.listdir(d)) == ['h.papp', 'icon.png', 'save.dat'] and not os.path.exists(sd + '/apps/hello'), os.listdir(d)); check('no updates any more', wait(lambda: 'Updates' not in screen()))
    pad('B'); time.sleep(1.2); c = open(data + '/launcher.conf').read(); check('the number of the list is kept', f'store {now + 50}\n' in c, c); stop(); root = first; start(); go('Store'); pad('A'); check('an older list is refused, also after a restart', says('older list')); make(hello, at=60, edit=lambda t: t.replace('dir hello', 'dir ../../x')); bad('a folder name that leads out', 'cannot be read')
    make(hello, big, uit, at=70, edit=lambda t: re.sub(r'(app test.ui(?:\n.*)*?\nneeds )', r'\1GPU9 ', t)); again(); check('what needs a newer launcher says so', says('newer launcher')); go('All'); pad('B'); make(hello, uit, at=80, edit=lambda t: re.sub('x86_64 (hello)', r'riscv \1', t)); go('Store'); pad('A'); check('an app for other processors only is not shown', says('1 app for this board') and 'Hello' not in screen())
    make(app('gm', 'gfx_demo', '1.0.0', 'game.gm'), uit, at=85); pad('B'); go('Store'); pad('A'); says('Gm'); pad('DOWN') if 'Gm' not in (ring() or '') else None; go('All'); pad('DOWN', 'A', 'A'); check('a game goes into the folder Games', says('Gm 1.0.0 is installed') and os.path.exists(sd + '/apps/Games/gm/gm.papp') and not os.path.exists(sd + '/apps/gm'), os.listdir(sd + '/apps')); pad('B')
    make(hello, uit, at=90); pad('B'); ctl('run', a.apps + '/uitest.papp', 'store', 'demo.hello'); check('an app sends the user to a page of the Store', wait(lambda: where() == 'box' and 'Says hello' in screen(), 8)); pad('B', 'B'); ctl('run', a.apps + '/uitest.papp', 'store', 'no.such'); check('or to one that is not there', wait(lambda: 'not in the Store' in screen(), 8)); pad('A', 'B')

    subprocess.run(['openssl', 'req', '-x509', '-newkey', 'ec', '-pkeyopt', 'ec_paramgen_curve:prime256v1', '-nodes', '-keyout', tmp + '/tls.key', '-out', tmp + '/tls.crt', '-days', '2', '-subj', '/CN=test', '-addext', 'subjectAltName=IP:127.0.0.1'], check=True, stderr=subprocess.DEVNULL)
    tls = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Server); c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); c.load_cert_chain(tmp + '/tls.crt', tmp + '/tls.key'); tls.socket = c.wrap_socket(tls.socket, server_side=True); threading.Thread(target=tls.serve_forever, daemon=True).start()
    conf('key ' + public, tls, 'https'); go('Store'); pad('A'); check('a server with a certificate nobody knows', says('could not prove')); conf(f'key {public}\nca {tmp}/tls.crt', tls, 'https'); again(); check('over TLS', says('2 apps'))
    Server.do_GET_ = Server.do_GET
    def down(self):
        if self.path.startswith('/go/'): self.send_response(302); self.send_header('Location', f'http://127.0.0.1:{web.server_port}/files/apps.lxs'); self.send_header('Content-Length', '0'); self.end_headers()
        else: self.do_GET_()
    pad('B'); wait(lambda: not helper()); Server.do_GET = down; go('Store'); pad('A'); check('it does not follow a way without TLS', says('failed') and '2 apps' not in screen()); Server.do_GET = Server.do_GET_; web.shutdown(); web.server_close(); tls.shutdown(); tls.server_close(); again(); check('no server', says('cannot be reached'))
    stop(); uikit.wrap = ['unshare', '-rm', 'sh', '-c', 'mount -t tmpfs -o size=8m none "$0" && exec unshare --map-user=1000 --map-group=1000 "$@"', sd + '/apps']
    if subprocess.run(['unshare', '-rm', 'true'], stderr=subprocess.DEVNULL).returncode: print('SKIP full card: unshare is not allowed here'); uikit.wrap = []; start(); go('Store'); pad('A')
    else:
        web = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Server); threading.Thread(target=web.serve_forever, daemon=True).start(); conf('key ' + public, web); make(big, uit, at=95); start(); go('Store'); pad('A'); says('2 apps'); pad('A', 'A'); check('a card without room', says('not enough room')); go('UI test', 'DOWN'); pad('A', 'A'); check('a smaller one still fits', says('UI test 1.0.0 is installed')); web.shutdown(); web.server_close(); again() if 'Try again' in screen() else (pad('B'), wait(lambda: not helper()), go('Store'), pad('A')); says('cannot be reached')
    os.kill(int(helper()), 9); check('lx-store ends: it says so', says('stopped working')); again(); check('and can be tried again', says('cannot be reached')); check('the launcher lost nothing', ctl('status').startswith('app'), ctl('status'))
finally: finish()
sys.exit(bool(failed))
