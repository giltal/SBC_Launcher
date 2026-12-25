#!/usr/bin/env python3
"""The home screen and the HOME menu, used with a pad, a keyboard and a mouse as a person would. Runs without a board.
  ui.py --bin DIR --apps DIR [--icons folder with <app>/icon.png] [--keep folder for the pictures]"""
import argparse, os, re, shutil, struct, subprocess, sys, tempfile, time, zlib
ap = argparse.ArgumentParser(); ap.add_argument('--bin', required=True); ap.add_argument('--apps', required=True); ap.add_argument('--icons'); ap.add_argument('--keep')
a = ap.parse_args(); a.bin, a.apps = map(os.path.abspath, (a.bin, a.apps)); here = os.path.dirname(os.path.abspath(__file__)); tmp = tempfile.mkdtemp(); keep = a.keep or tmp; os.makedirs(keep, exist_ok=True); failed = []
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
BTN = dict(A=0, B=1, X=2, Y=3, SELECT=8, START=9, HOME=12, UP=16, DOWN=17, LEFT=18, RIGHT=19)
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

install('hello', 'hello'); install('gfx_demo', 'gfx_demo'); install('input_test', 'input_test'); install('selftest', 'selftest'); install('audio_test', 'tools/audio_test'); install('text', 'broken'); install('gfx_demo', 'zz', 'doom')
os.makedirs(sd + '/apps/hello/sub'); open(sd + '/apps/hello/sub/file', 'w').write('x'); os.symlink('/etc', sd + '/apps/link'); open(sd + '/apps/broken/icon.png', 'wb').write(b'\x89PNG\r\n\x1a\n' + b'\xff' * 200)
open(data + '/launcher.conf', 'w').write('volume 100\nhidden 1\n')
open(tmp + '/home.txt', 'w').write('SBC Launcher\n192.0.2.7\nDevLink PIN 123456\n')
def start():
    global core
    core = subprocess.Popen([a.bin + '/lx-core', '--headless', '--no-cgroup', '--run', a.bin + '/lx-run', '--socket', tmp + '/s', '--maps', here + '/../core', '--profile', here + '/../boards/rock2f.toml', '--scan', a.bin + '/lx-scan', '--sd', sd, '--data', data, '--home-text', tmp + '/home.txt'],
        stderr=open(tmp + '/log', 'a'))
    wait(lambda: os.path.exists(tmp + '/s') and 'installed' in screen())
def stop(): ctl('quit'); core.wait(10); os.path.exists(tmp + '/s') and os.unlink(tmp + '/s')
def apps_shown(): return re.findall(r'^(?:> ?)?(.+)$', screen(), re.M)
try:
    start()
    check('the home screen shows the apps of the card', wait(lambda: 'Hello' in screen() and 'tools' in screen()) and '192.0.2.7' in screen(), open(tmp + '/log').read())
    s = shot('home'); check('it fills the screen', s[0] == 1920 and s[2](10, 10)[2] > 30 and s[2](1900, 1070) != (0, 0, 0), s[2](10, 10))
    ctl('input', 'pad', 1, '0'); first = ring()
    seen = [first] + [(pad('RIGHT'), ring())[1] for _ in range(4)]
    check('the pad moves the ring from tile to tile', seen == ['folder tools', 'Gfx demo', 'Gfx demo', 'Hello', 'Input test'], seen); shot('home-ring')
    ctl('input', 'pad', 1, '0', '-30000', '0', '0', '0'); time.sleep(1.2); ctl('input', 'pad', 1, '0'); check('a held stick repeats', ring() == first, ring())

    go('Hello'); pad('X'); check('X opens the menu of a tile', where() == 'box' and 'Version' in screen()); shot('tile-menu')
    pad('B'); check('B closes it, and the ring is where it was', where() == 'home' and ring() == 'Hello')
    pad('X'); go('Move to folder', 'DOWN'); pad('A'); check('folders to move to', 'tools' in screen() and 'New folder' in screen()); go('tools', 'DOWN'); pad('A')
    check('the app is in the folder', wait(lambda: 'Hello' not in screen() and os.path.exists(sd + '/apps/tools/hello/hello.papp')), os.listdir(sd + '/apps'))
    go('folder tools'); pad('A'); check('A opens the folder', wait(lambda: 'Hello' in screen() and 'Back' in screen())); shot('folder')
    go('Hello'); pad('X'); go('Move to main page', 'DOWN'); pad('A'); wait(lambda: 'Hello' not in screen()); pad('B')
    check('and back on the main page', wait(lambda: 'Hello' in screen()) and os.path.exists(sd + '/apps/hello/sub/file'))

    ctl('input', 'key', 0x0B, 1); ctl('input', 'key', 0x0B, 0); typed('ello'); check('typing on the home screen searches', where() == 'search' and '1 found' in screen() and '[hello]' in screen())
    shot('search'); key(0x29); check('Esc goes back', where() == 'home')
    go('Search apps'); pad('A'); check('search with the pad: a keyboard on the screen', where() == 'search'); pad('RIGHT', 'RIGHT', 'A'); shot('search-pad'); check('it types', '[]' not in screen()); pad('B')

    ctl('screen'); go('New folder'); check('New folder can be reached', ring() == 'New folder', ring()); pad('A')
    check('a name is asked', where() == 'name'); shot('name'); key(*[0x2A] * 10); typed('games'); key(0x28); check('the folder is made', wait(lambda: 'games' in screen()) and os.path.isdir(sd + '/apps/games'))
    go('folder games'); pad('X'); go('Rename', 'DOWN'); pad('A'); key(*[0x2A] * 10); typed('old'); key(0x28); check('and renamed', wait(lambda: os.path.isdir(sd + '/apps/old')))
    wait(lambda: 'old' in screen()); go('folder old'); pad('X'); go('Delete', 'DOWN'); pad('A'); check('deleting asks first', 'No app is deleted' in screen() and ring() == 'Cancel'); go('Delete', 'DOWN'); pad('A')
    check('and deleted', wait(lambda: not os.path.exists(sd + '/apps/old')))

    names = [n for n in apps_shown() if n == 'Gfx demo']; check('two copies of an app are two tiles', len(names) == 2, names)
    install('hello', 'fresh'); check('an app that arrives appears by itself', wait(lambda: apps_shown().count('Hello') == 2))
    go('Hello'); pad('X'); go('Remove', 'DOWN'); pad('A'); check('removing asks first', 'deletes' in screen() and ring() == 'Cancel'); pad('DOWN', 'A')
    check('the app is removed, the other stays', wait(lambda: apps_shown().count('Hello') == 1) and os.path.exists('/etc/passwd'), os.listdir(sd + '/apps'))

    go('Search apps'); go(''); pad('RIGHT', 'A'); check('settings', where() == 'settings', ring())
    v = re.search(r'(\d+)%', screen()).group(1); pad('LEFT', 'LEFT'); check('left makes it quieter', v == '100' and '90%' in screen()); shot('settings')
    pad('DOWN', 'A', 'DOWN', 'A'); check('time zones', where() == 'box' and 'Jerusalem' in screen()); go('Jerusalem', 'DOWN'); shot('zones'); pad('A'); check('one is chosen', 'Jerusalem' in screen() and where() == 'settings')
    pad('B'); time.sleep(1.3); c = open(data + '/launcher.conf').read(); check('settings are kept', 'volume 90' in c and 'hidden 0' in c and 'zone Jerusalem' in c and 'Hello' not in screen(), c)
    go(''); pad('RIGHT', 'A', 'DOWN', 'A', 'B'); check('developer apps can be shown', 'Hello' in screen())

    # a game, and the HOME menu over it
    go('Gfx demo'); n = ring(); pad('A'); check('A starts the app', wait(lambda: running() and 'frames 0 ' not in ctl('status')), ctl('status')); time.sleep(0.6)
    t = time.time(); pad('HOME'); w = where(); check('HOME opens the menu', w == 'menu' and 'is paused' in screen() and ring() == 'Resume', w); time.sleep(0.1)
    p1 = shot('menu'); f1 = re.search(r'frames (\d+)', ctl('status')).group(1); time.sleep(0.3); p2 = shot('menu2'); f2 = re.search(r'frames (\d+)', ctl('status')).group(1)
    check('the app stands still behind it', f1 == f2, (f1, f2))
    pad('DOWN', 'LEFT', 'LEFT'); check('volume in the menu', '80%' in screen())
    go('Screenshot', 'DOWN'); pad('A'); check('a screenshot is saved', wait(lambda: 'Saved' in screen())); sh = os.listdir(sd + '/screenshots')
    g = png(sd + '/screenshots/' + sh[0]); m = shot('menu3'); check('without the menu in it', sum(g[2](960, 300)) != sum(m[2](960, 300)) and re.match(r'gfx_demo-\d{8}-\d{6}\.png', sh[0]), sh)
    pad('HOME'); time.sleep(0.3); check('HOME again goes on', running() and int(re.search(r'frames (\d+)', ctl('status')).group(1)) > int(f2) and where() != 'menu')
    pad('HOME'); go('Quit to home', 'DOWN'); pad('A'); check('Quit ends the app', wait(lambda: not running()) and wait(lambda: where() == 'home')); time.sleep(0.2)
    check('the app that ran last is first, with the ring', ring() == n and apps_shown().index(n) < apps_shown().index('folder tools'), ring()); shot('home-after')

    go('text'); pad('A'); check('an app that cannot start says why', wait(lambda: 'cannot start' in screen())); shot('cannot'); pad('A'); check('OK closes it', where() == 'home')
    subprocess.Popen([a.bin + '/lx-ctl', '-s', tmp + '/s', 'run', a.apps + '/hello.papp', 'hang'], stdout=subprocess.DEVNULL); wait(running); time.sleep(0.3)
    pad('HOME'); check('the menu opens over a hung app', where() == 'menu'); go('Quit to home', 'DOWN'); pad('A'); check('and ends it', wait(lambda: not running(), 6))
    subprocess.Popen([a.bin + '/lx-ctl', '-s', tmp + '/s', 'run', a.apps + '/hello.papp', 'loop'], stdout=subprocess.DEVNULL); wait(running); pad('HOME'); ctl('stop', 1000); check('ended from a PC while paused: home', wait(lambda: not running() and where() == 'home'))

    d = lambda: int(re.search(r'draws (\d+)', screen()).group(1)); x = d(); time.sleep(3); y = d(); check('an idle home screen is hardly drawn', y - x <= 8, (x, y))
    ctl('input', 'mouse', -3000, -3000); ctl('input', 'mouse', 180, 420); shot('mouse')
    shutil.rmtree(sd + '/apps/gfx_demo'); check('an app that goes disappears', wait(lambda: len([q for q in apps_shown() if q == n]) == 1))
    stop(); c = open(data + '/launcher.conf').read(); open(data + '/launcher.conf', 'w').write(c.replace('hidden 1', 'hidden 0')); start(); wait(lambda: 'folder tools' in screen()); check('after a restart: the settings are back, developer apps are hidden', 'Hello' not in screen() and 'hidden 0' in open(data + '/launcher.conf').read())
finally:
    ctl('quit')
    try: core.wait(5)
    except Exception: core.kill()
    if failed: print(open(tmp + '/log').read()[-3000:])
    shutil.rmtree(tmp, ignore_errors=True)
print(f'{len(failed)} failed'); sys.exit(bool(failed))
