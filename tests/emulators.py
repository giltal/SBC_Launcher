#!/usr/bin/env python3
"""The console emulators of the P4, each with a game of our own (tiny_roms.py): chosen in the picker, played, left, and back in the picker.
  emulators.py --bin DIR --apps DIR (with nes/nes.papp and so on: papp_build.py makes them) [--part nes|gb|sms|test|testgl] [--keep DIR]      needs unshare"""
from uikit import *
import uikit
subprocess.run([sys.executable, here + '/tiny_roms.py', sd + '/roms'], check=True)
uikit.wrap = ['unshare', '-rm', 'sh', here + '/with-sd.sh', sd]; uikit.card = '/sd'
os.environ['SDROOT'] = '/tmp/sdroot-emu' + (a.part or '')
os.makedirs(sd + '/roms/test'); open(sd + '/roms/test/tiny.tst', 'w').write('2 0 160 120 133\n')
for n in ('nes', 'gb', 'sms', 'test', 'testgl'):
    if a.part == n or (not a.part and n != 'testgl'): os.makedirs(f'{sd}/apps/{n}'); shutil.copy(f'{a.apps}/{n}/{n}.papp', f'{sd}/apps/{n}')
old = f'{sd}/odroid/data/test/tiny.tst.sav'                # of the P4's emulator, which ours replaced: another format, so it is neither offered nor written over
os.makedirs(os.path.dirname(old)); open(old, 'w').write('from the P4')
def frames(): return int(re.search(r'frames (\d+)', ctl('status')).group(1))
def hold(b): ctl('input', 'pad', 1, hex(1 << BTN[b])); time.sleep(0.12); ctl('input', 'pad', 1, '0'); time.sleep(0.05)      # a game looks once per picture
def play(n, game):
    p = subprocess.Popen([a.bin + '/lx-ctl', '-s', tmp + '/s', 'run', f'/sd/apps/{n}/{n}.papp'], stdout=open(f'{tmp}/{n}.out', 'w'), stderr=subprocess.STDOUT)
    log = lambda: open(f'{tmp}/{n}.out').read()
    check(f'{n}: the picker shows the game', wait(lambda: where() == 'pick' and game in screen()), log()); n == 'test' and check('test: an old save is not offered', '(save)' not in screen(), screen()); pad('HOME'); check(f'{n}: no Game menu over the picker', where() == 'menu' and 'Game menu' not in screen()); pad('A'); wait(lambda: where() == 'pick'); key(0x4C); typed(game.lower()); wait(lambda: game in (ring() or '')); pad('START')
    ok = wait(lambda: 'frames' in ctl('status') and frames() > 60, 8); s = shot(n); mid = {s[2](x, y) for x in range(500, 1400, 45) for y in range(200, 900, 35)}
    check(f'{n}: it plays', ok and len(mid) > 1, (frames() if ok else ctl('status'), mid, log()))
    f = frames(); time.sleep(1); f = frames() - f; check(f'{n}: at the speed of the console', 55 <= f <= 62, f)
    pad('HOME'); check(f'{n}: HOME has the menu of the game', where() == 'menu' and 'Game menu' in screen()); n == 'test' and shot('home-menu'); go('Game menu', 'DOWN'); pad('A'); check(f'{n}: and opens it', wait(lambda: where() == 'box' and 'Save game' in screen()), log())
    pad('A'); f = frames(); check(f'{n}: the game goes on', wait(lambda: where() != 'box' and frames() > f + 20)); time.sleep(0.4); check(f'{n}: and it does not open twice', where() != 'box')
    hold('X'); check(f'{n}: X opens the menu of the emulator', wait(lambda: where() == 'box' and 'Game menu' in screen()), log()); shot(n + '-menu'); go('Volume', 'DOWN'); pad('A'); check(f'{n}: with the volume', wait(lambda: where() == 'volume')); pad('LEFT', 'B')
    wait(lambda: where() == 'box'); go('Save game', 'DOWN'); pad('A'); wait(lambda: where() != 'box'); time.sleep(1)
    if where() != 'pick': hold('X'); wait(lambda: where() == 'box'); go('Exit game', 'DOWN'); pad('A')                      # with NES, saving leaves the game
    check(f'{n}: leaving the game: the picker again, with the save', wait(lambda: where() == 'pick' and '(save) ' + game in screen(), 8), log())
    pad('A'); wait(lambda: where() == 'box'); check(f'{n}: Resume', ring() == 'Resume'); pad('A'); check(f'{n}: and it plays on', wait(lambda: 'frames' in ctl('status') and frames() > 60, 8), log())
    # not all of them look whether they have to end: then they are ended after two seconds, as on the P4
    pad('HOME'); go('Quit to home', 'DOWN'); pad('A'); check(f'{n}: Quit from the HOME menu', wait(lambda: p.poll() is not None) and re.search('signal 0 forced 0|signal 9 forced 1', log()), log())
def shape(name, words, box):
    '''The test core's marked corners, in a picture that has to fill just this part of the screen'''
    open(f'{sd}/roms/test/{name}.tst', 'w').write(words)
    p = subprocess.Popen([a.bin + '/lx-ctl', '-s', tmp + '/s', 'run', '/sd/apps/test/test.papp', f'/sd/roms/test/{name}.tst', 'play', '2'], stdout=open(f'{tmp}/{name}.out', 'w'), stderr=subprocess.STDOUT)
    ok = wait(lambda: 'frames' in ctl('status') and frames() > 20, 8); s = shot('retro-' + name); p.wait(); x0, y0, x1, y1 = box
    see = [s[2](x, y) for x, y in ((x0 + 9, y0 + 9), (x1 - 9, y0 + 9), (x0 + 9, y1 - 9), (x1 - 9, y1 - 9))] + [s[2](x, y) for x, y in ((x0 - 9, y0 + 99), (x1 + 9, y0 + 99)) if 0 <= x < 1920] + [s[2](900, y) for y in (y0 - 9, y1 + 9) if 0 <= y < 1080]
    want = [(255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 255)] + [(0, 0, 0)] * (len(see) - 4)
    check(f'test: {name}', ok and all(abs(i - j) < 9 for c, d in zip(see, want) for i, j in zip(c, d)), (see, open(f'{tmp}/{name}.out').read()))
def retro():
    log = open(f'{tmp}/test.out').read()
    check('test: the core\'s options: ours, and its own where ours is none it knows', 'options fast red' in log and 'has no value pink' in log, log)
    check('test: the saved game came back', 'back at picture' in log, log)
    check('test: the save of the emulator before ours is as it was', open(old).read() == 'from the P4' and os.path.exists(old[:-4] + '.state'))
    r = open(f'{sd}/odroid/data/test/tiny.tst.srm', 'rb').read(); check('test: the battery memory is kept from start to start', len(r) == 16 and r[0] >= 1, (r, log))
    shape('15 bit', '0 0 320 240 133', (240, 0, 1680, 1080)); shape('32 bit, wide pixels', '1 0 160 240 133', (240, 0, 1680, 1080)); shape('16 bit, narrow pixels', '2 0 640 240 133', (240, 0, 1680, 1080))
    shape('a quarter turn', '1 1 320 240 75', (555, 0, 1365, 1080)); shape('half a turn', '2 2 320 240 133', (240, 0, 1680, 1080)); shape('three quarters', '0 3 320 240 75', (555, 0, 1365, 1080)); shape('no shape given', '2 0 480 270 0', (0, 0, 1920, 1080))
    out = subprocess.run([a.bin + '/lx-ctl', '-s', tmp + '/s', 'run', '/sd/apps/test/test.papp', '/sd/roms/test/tiny.tst', 'speed', '6', 'test_speed=faster'], capture_output=True, text=True); out = out.stdout + out.stderr
    m = re.search(r'speed (\d+)', out); check('test: as fast as it can, with an option of the test', m and int(m[1]) > 150 and 'options faster red' in out, out)
def names():
    '''Full names in the list: the app's own, in place of older ones it wrote, but never in place of the user's'''
    open(f'{sd}/roms/test/slug.tst', 'w').write('2 0 160 120 133\n'); at = f'{sd}/roms/test/gamenames.txt'
    check('test: the names are in the game folder', open(at).read().startswith('# From Test Emulator ') and 'slug=The Slug: "Test" 1' in open(at).read())
    for text, see, what in (('# From Test Emulator 0.1\nslug=Old\n', 'The Slug: "Test" 1', 'the list has the full name, renewed'), ('slug=Mine\n', 'Mine', 'names the user wrote stay')):
        open(at, 'w').write(text); p = subprocess.Popen([a.bin + '/lx-ctl', '-s', tmp + '/s', 'run', '/sd/apps/test/test.papp'], stdout=open(f'{tmp}/names.out', 'w'), stderr=subprocess.STDOUT)
        check('test: ' + what, wait(lambda: where() == 'pick' and see in screen()), (screen(), open(f'{tmp}/names.out').read())); ctl('stop', 2000); p.wait()
def gl():                                                # drawn by the GPU, but only every second picture that is reported: the one before has to stay
    open(f'{sd}/roms/test/gl.tst', 'w').write('2 0 640 480 133\n'); at = f'{tmp}/gl.out'
    p = subprocess.Popen([a.bin + '/lx-ctl', '-s', tmp + '/s', 'run', '/sd/apps/testgl/testgl.papp', '/sd/roms/test/gl.tst', 'play', '6', 'look=1'], stdout=open(at, 'w'), stderr=subprocess.STDOUT)
    ok = wait(lambda: 'frames' in ctl('status') and frames() > 20, 8); s = shot('retro-gl'); p.wait(); log = open(at).read()
    see = [s[2](x, y) for x, y in ((260, 20), (1660, 20), (260, 1060), (1660, 1060), (960, 540))]; want = [(255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 255), (96, 96, 112)]
    check('testgl: the picture is whole', ok and all(abs(i - j) < 9 for c, d in zip(see, want) for i, j in zip(c, d)), (see, log))
    m = re.search(r'flashes (\d+), plain pictures (\d+), light (\w+)', log); check('testgl: a picture that was not drawn is the one before it, no flash', m and m[1] == m[2] == '0' and len(set(re.findall('..', m[3]))) == 1, log)
    check('testgl: the core finds its GL as it was', 'GL changed' not in log and 'GL error' not in log, log)
try:
    start()
    for n, g in (('nes', 'tiny'), ('nes', 'Zipped'), ('gb', 'tiny'), ('sms', 'tiny'), ('test', 'tiny')):
        if a.part in (None, n): play(n, g)
    if a.part in (None, 'test'): retro(); names()
    if a.part == 'testgl': gl()
finally: finish()
sys.exit(bool(failed))
