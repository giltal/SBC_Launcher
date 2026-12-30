#!/usr/bin/env python3
"""The home screen and the HOME menu, used with a pad, a keyboard and a mouse as a person would. Runs without a board.
  ui.py --bin DIR --apps DIR [--icons folder with <app>/icon.png] [--keep folder for the pictures]"""
from uikit import *
install('hello', 'hello'); install('gfx_demo', 'gfx_demo'); install('input_test', 'input_test'); install('selftest', 'selftest'); install('audio_test', 'tools/audio_test'); install('text', 'broken'); install('gfx_demo', 'zz', 'doom')
os.makedirs(sd + '/apps/hello/sub'); open(sd + '/apps/hello/sub/file', 'w').write('x'); os.symlink('/etc', sd + '/apps/link'); open(sd + '/apps/broken/icon.png', 'wb').write(b'\x89PNG\r\n\x1a\n' + b'\xff' * 200)
open(data + '/launcher.conf', 'w').write('volume 100\nhidden 1\n')
open(tmp + '/home.txt', 'w').write('SBC Launcher\n192.0.2.7\nDevLink PIN 123456\n')
def settings(): go('Search apps'); go(''); pad('RIGHT', 'A')
def apps_shown(): return re.findall(r'^(?:> ?)?(.+)$', screen(), re.M)
def icons():                                            # what lx-scan finds: name -> has a picture
    b = subprocess.run([a.bin + '/lx-scan', '--icons', here + '/../core/icons', tmp + '/ic'], stdout=subprocess.PIPE, check=True).stdout; n = 352 + 112 * 112 * 4
    return [(b[i + 224:i + 256].split(b'\0')[0].decode(), b[i + 346], b[i + 347]) for i in range(0, len(b), n)]
for f, i in (('Emulators/snes', 'emu.snes'), ('Mine/x', 'some.app'), ('Games/up', '../emu.snes')):
    os.makedirs(tmp + '/ic/' + f); b = bytearray(open(a.apps + '/hello.papp', 'rb').read()); k = b.index(b'MANF'); b[k + 8:k + 40] = i.encode().ljust(32, b'\0'); b[k + 40:k + 72] = f.split('/')[1].encode().ljust(32, b'\0'); open(tmp + '/ic/' + f + '/a.papp', 'wb').write(b)
got = icons(); check('emulators and folders without a picture get ours, others none; the Store is first', got[0] == ('', 1, 1) and dict((x[0], x[1]) for x in got[1:]) == dict(Emulators=1, snes=1, Mine=0, x=0, Games=1, up=0) and not any(x[2] for x in got[1:]), got)
try:
    start()
    check('the home screen shows the apps of the card', wait(lambda: 'Hello' in screen() and 'tools' in screen()) and '192.0.2.7' in screen(), open(tmp + '/log').read())
    s = shot('home'); check('it fills the screen', s[0] == 1920 and s[2](10, 10)[2] > 30 and s[2](1900, 1070) != (0, 0, 0), s[2](10, 10))
    check('the Store is the first tile, then folders, then apps; the ring is not on the Store', re.findall('^(?:> )?(Store|folder tools|Gfx demo|Hello|Input test)$', screen(), re.M) == ['Store', 'folder tools', 'Gfx demo', 'Gfx demo', 'Hello', 'Input test'] and ring() == 'folder tools', screen())
    ctl('input', 'pad', 1, '0'); first = ring()
    seen = [first] + [(pad('RIGHT'), ring())[1] for _ in range(4)]
    check('the pad moves the ring from tile to tile', seen == ['folder tools', 'Gfx demo', 'Gfx demo', 'Hello', 'Input test'], seen); shot('home-ring')
    ctl('input', 'pad', 1, '0', '-30000', '0', '0', '0'); time.sleep(1.2); ctl('input', 'pad', 1, '0'); check('a held stick repeats', ring() == 'Store', ring()); pad('RIGHT')

    ring() == first and pad('LEFT'); check('the Store can be reached', ring() == 'Store'); pad('X'); check('and has no menu', where() == 'home'); install('hello', 'late'); wait(lambda: apps_shown().count('Hello') == 2); check('the ring stays on it when an app comes', ring() == 'Store'); shutil.rmtree(sd + '/apps/late'); wait(lambda: apps_shown().count('Hello') == 1); pad('RIGHT')
    go('Hello'); pad('X'); check('X opens the menu of a tile', where() == 'box' and 'Version' in screen()); shot('tile-menu')
    pad('B'); check('B closes it, and the ring is where it was', where() == 'home' and ring() == 'Hello')
    pad('X'); go('Move to folder', 'DOWN'); pad('A'); check('folders to move to', 'tools' in screen() and 'New folder' in screen()); go('tools', 'DOWN'); pad('A')
    check('the app is in the folder', wait(lambda: 'Hello' not in screen() and os.path.exists(sd + '/apps/tools/hello/hello.papp')), os.listdir(sd + '/apps'))
    go('folder tools'); pad('A'); check('A opens the folder', wait(lambda: 'Hello' in screen() and 'Back' in screen())); shot('folder')
    go('Hello'); pad('X'); go('Move to main page', 'DOWN'); pad('A'); wait(lambda: 'Hello' not in screen()); pad('B')
    check('and back on the main page', wait(lambda: 'Hello' in screen()) and os.path.exists(sd + '/apps/hello/sub/file'))

    ctl('input', 'key', 0x0B, 1); ctl('input', 'key', 0x0B, 0); typed('ello'); check('typing on the home screen searches', where() == 'search' and '1 found' in screen() and '[hello]' in screen())
    shot('search'); key(0x29); check('Esc goes back', where() == 'home'); typed('sto'); check('the Store is found too', '1 found' in screen() and ring() == 'Store'); key(0x29)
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
    go('None', 'DOWN'); pad('RIGHT', 'A', 'DOWN'); go('Not set (UTC)', 'DOWN'); pad('A'); check('time zones', where() == 'box' and 'Jerusalem' in screen()); go('Jerusalem', 'DOWN'); shot('zones'); pad('A'); check('one is chosen', 'Jerusalem' in screen() and where() == 'settings')
    pad('B'); time.sleep(1.3); c = open(data + '/launcher.conf').read(); check('settings are kept', 'volume 90' in c and 'hidden 0' in c and 'zone Jerusalem' in c and 'Hello' not in screen(), c)
    go(''); pad('RIGHT', 'A'); go('None', 'DOWN'); pad('RIGHT', 'A', 'B'); check('developer apps can be shown', 'Hello' in screen())

    # Settings -> Controller
    mine = sd + '/config/gamepads_mine.txt'; order = 'UP DOWN LEFT RIGHT B A X Y L1 R1 L2 R2 SELECT START L3 R3'.split()      # A and B are the other way round on this one
    def hold(b, t=0.03): ctl('input', 'pad', 1, hex(BTN[b] < 32 and 1 << BTN[b])); time.sleep(t); ctl('input', 'pad', 1, '0')
    def controller(): go('Search apps'); go(''); pad('RIGHT', 'A', 'DOWN', 'RIGHT'); go('DevLink', 'DOWN'); pad('A')
    BTN.update(L3=10, R3=11)
    controller(); check('the settings know the controller', where() == 'box' and 'Player 1: DevLink' in screen() and 'Remove' not in screen()); pad('A'); check('it asks for the first button', where() == 'map' and 'Press D-pad up' in screen()); shot('map')
    for i, b in enumerate(order):
        if i == 5: check('one button cannot be two', (hold('B'), 'Press B' in screen())[1])
        if i == 6: shot('map-half')
        hold(b)
    check('all buttons are set and kept', wait(lambda: where() == 'box' and 'The buttons are set' in screen()) and '0000:0000  A=B B=A  # DevLink' in open(mine).read(), os.path.exists(mine) and open(mine).read()); shot('map-done'); pad('A')
    check('back in the settings', where() == 'settings' and ring() == 'DevLink'); pad('A', 'A'); hold('UP'); hold('HOME', 0.1); check('HOME is a button like the others there', where() == 'map'); time.sleep(0.1); ctl('input', 'pad', 1, '1'); time.sleep(2.2); check('a held button stops it', where() == 'settings'); ctl('input', 'pad', 1, '0')
    check('and changes nothing', 'A=B B=A' in open(mine).read()); pad('A', 'A'); key(0x29); check('so does Esc', where() == 'settings')
    pad('A'); check('now they can be removed', 'as you have set them' in screen()); go('Remove my settings', 'DOWN'); pad('A'); check('removed', wait(lambda: where() == 'box' and 'are removed' in screen()) and '0000' not in open(mine).read(), open(mine).read()); pad('A', 'B')
    check('home again', where() == 'home')

    # a game, and the HOME menu over it
    go('Gfx demo'); n = ring(); pad('A'); check('A starts the app', wait(lambda: running() and 'frames 0 ' not in ctl('status')), ctl('status')); time.sleep(0.6)
    t = time.time(); pad('HOME'); w = where(); check('HOME opens the menu', w == 'menu' and 'is paused' in screen() and ring() == 'Resume' and 'Game menu' not in screen(), w); time.sleep(0.1)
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

    settings(); v = int(re.search(r'(\d+)%', screen()).group(1)); pad('LEFT'); pad('B'); settings(); pad('B'); time.sleep(1.3); check('opening the settings again at once loses nothing', f'volume {v - 5}\n' in open(data + '/launcher.conf').read(), open(data + '/launcher.conf').read())

    # an app that crashes
    install('crasher', 'crasher'); wait(lambda: 'Crasher' in screen()); go('Crasher'); pad('A'); check('a crash is told', wait(lambda: 'Crasher stopped working' in screen()) and ring() == 'OK' and wait(lambda: os.path.exists(sd + '/crash_reports/crasher.papp.txt'))); shot('crash')
    go('Details', 'DOWN'); pad('A'); check('with the details', 'Report' in screen() and 'crasher.papp' in screen()); shot('crash-details'); d0 = shot('crash-details')[2](960, 400); pad('DOWN', 'DOWN', 'DOWN', 'DOWN'); shot('crash-details-end'); pad('B')
    go('Crasher'); pad('A'); wait(lambda: 'stopped working' in screen()); go('Start it again', 'DOWN'); pad('A'); check('and it can be started again', wait(lambda: 'stopped working' in screen())); pad('B'); check('B closes it', where() == 'home'); shutil.rmtree(sd + '/apps/crasher')

    # the app that starts at boot
    auto = sd + '/config/autostart.txt'
    def again(first=True): stop(); first and os.path.exists(tmp + '/once') and os.unlink(tmp + '/once'); start()
    settings(); go('None', 'DOWN'); pad('A'); check('choosing the app for the start', where() == 'search'); shot('auto-pick'); typed('gfx'); key(0x28)
    check('it is kept as on the P4', where() == 'settings' and ring() == 'Gfx demo' and wait(lambda: os.path.exists(auto) and open(auto).read() == sd + '/apps/gfx_demo/gfx_demo.papp\n'), open(auto).read())
    again(); check('at the next start it says so', wait(lambda: where() == 'starting') and 'Starting Gfx demo' in screen()); shot('auto'); t = time.time(); check('and starts it', wait(lambda: running(), 4) and 1.5 < time.time() - t < 3, time.time() - t); ctl('stop', 1000); check('after it: home', wait(lambda: where() == 'home'))
    again(False); time.sleep(0.5); check('not when only the launcher starts again', where() == 'home')
    again(); wait(lambda: where() == 'starting'); pad('B'); check('any button keeps the launcher', where() == 'home'); time.sleep(2.7); check('for good', not running())
    settings(); go('Gfx demo', 'DOWN'); pad('A'); go('None', 'DOWN'); pad('A'); check('and none again', where() == 'settings' and ring() == 'None' and wait(lambda: not os.path.exists(auto)), ring()); pad('B')

    d = lambda: int(re.search(r'draws (\d+)', screen()).group(1)); x = d(); time.sleep(3); y = d(); check('an idle home screen is hardly drawn', y - x <= 8, (x, y))
    ctl('input', 'mouse', -3000, -3000); ctl('input', 'mouse', 180, 420); shot('mouse')
    shutil.rmtree(sd + '/apps/gfx_demo'); check('an app that goes disappears', wait(lambda: len([q for q in apps_shown() if q == n]) == 1))
    # The board's power button, with stand-ins for poweroff and reboot first in PATH: this is somebody's PC
    off = tmp + '/off'; bins = tmp + '/bins'; os.makedirs(bins)
    for n in ('poweroff', 'reboot'): open(f'{bins}/{n}', 'w').write(f'#!/bin/sh\necho {n} >> {off}\n'); os.chmod(f'{bins}/{n}', 0o755)
    stop(); path = os.environ['PATH']; os.environ['PATH'] = bins + ':' + path; start(); os.environ['PATH'] = path
    ctl('input', 'power'); check('the power button shuts down', wait(lambda: os.path.exists(off) and open(off).read() == 'poweroff\n')); os.path.exists(off) and os.unlink(off)
    r = subprocess.Popen([a.bin + '/lx-ctl', '-s', tmp + '/s', 'run', sd + '/apps/input_test/input_test.papp'], stdout=subprocess.PIPE, stderr=subprocess.STDOUT); up = wait(running); ctl('input', 'power')
    check('an app is ended first', wait(lambda: os.path.exists(off) and open(off).read() == 'poweroff\n', 6) and not running(), ctl('status')); r.wait(5)

    stop(); c = open(data + '/launcher.conf').read(); open(data + '/launcher.conf', 'w').write(c.replace('hidden 1', 'hidden 0')); start(); wait(lambda: 'folder tools' in screen()); check('after a restart: the settings are back, developer apps are hidden', 'Hello' not in screen() and 'hidden 0' in open(data + '/launcher.conf').read())
finally: finish()
sys.exit(bool(failed))
