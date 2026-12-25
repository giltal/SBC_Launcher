#!/usr/bin/env python3
"""The console emulators of the P4, each with a game of our own (tiny_roms.py): chosen in the picker, played, left, and back in the picker.
  emulators.py --bin DIR --apps DIR (with nes/nes.papp and so on: papp_build.py makes them) [--part nes|gb|sms] [--keep DIR]      needs unshare"""
from uikit import *
import uikit
subprocess.run([sys.executable, here + '/tiny_roms.py', sd + '/roms'], check=True)
uikit.wrap = ['unshare', '-rm', 'sh', here + '/with-sd.sh', sd]; uikit.card = '/sd'
os.environ['SDROOT'] = '/tmp/sdroot-emu' + (a.part or '')
for n in ('nes', 'gb', 'sms'): os.makedirs(f'{sd}/apps/{n}'); shutil.copy(f'{a.apps}/{n}/{n}.papp', f'{sd}/apps/{n}')
def frames(): return int(re.search(r'frames (\d+)', ctl('status')).group(1))
def hold(b): ctl('input', 'pad', 1, hex(1 << BTN[b])); time.sleep(0.12); ctl('input', 'pad', 1, '0'); time.sleep(0.05)      # a game looks once per picture
def play(n, game):
    p = subprocess.Popen([a.bin + '/lx-ctl', '-s', tmp + '/s', 'run', f'/sd/apps/{n}/{n}.papp'], stdout=open(f'{tmp}/{n}.out', 'w'), stderr=subprocess.STDOUT)
    log = lambda: open(f'{tmp}/{n}.out').read()
    check(f'{n}: the picker shows the game', wait(lambda: where() == 'pick' and game in screen()), log()); key(0x4C); typed(game.lower()); wait(lambda: game in (ring() or '')); pad('START')
    ok = wait(lambda: 'frames' in ctl('status') and frames() > 60, 8); s = shot(n); mid = {s[2](x, y) for x in range(500, 1400, 45) for y in range(200, 900, 35)}
    check(f'{n}: it plays', ok and len(mid) > 1, (frames() if ok else ctl('status'), mid, log()))
    f = frames(); time.sleep(1); f = frames() - f; check(f'{n}: at the speed of the console', 55 <= f <= 62, f)
    hold('X'); check(f'{n}: X opens the menu of the emulator', wait(lambda: where() == 'box' and 'Game menu' in screen()), log()); shot(n + '-menu'); go('Volume', 'DOWN'); pad('A'); check(f'{n}: with the volume', wait(lambda: where() == 'volume')); pad('LEFT', 'B')
    wait(lambda: where() == 'box'); go('Save game', 'DOWN'); pad('A'); wait(lambda: where() != 'box'); time.sleep(1)
    if where() != 'pick': hold('X'); wait(lambda: where() == 'box'); go('Exit game', 'DOWN'); pad('A')                      # with NES, saving leaves the game
    check(f'{n}: leaving the game: the picker again, with the save', wait(lambda: where() == 'pick' and '(save) ' + game in screen(), 8), log())
    pad('A'); wait(lambda: where() == 'box'); check(f'{n}: Resume', ring() == 'Resume'); pad('A'); check(f'{n}: and it plays on', wait(lambda: 'frames' in ctl('status') and frames() > 60, 8), log())
    # not all of them look whether they have to end: then they are ended after two seconds, as on the P4
    pad('HOME'); go('Quit to home', 'DOWN'); pad('A'); check(f'{n}: Quit from the HOME menu', wait(lambda: p.poll() is not None) and re.search('signal 0 forced 0|signal 9 forced 1', log()), log())
try:
    start()
    for n, g in (('nes', 'tiny'), ('nes', 'Zipped'), ('gb', 'tiny'), ('sms', 'tiny')):
        if a.part in (None, n): play(n, g)
finally: finish()
sys.exit(bool(failed))
