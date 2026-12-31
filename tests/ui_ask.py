#!/usr/bin/env python3
"""The file picker and the other screens an app can call up, used with a pad, a keyboard and a mouse. Runs without a board.
  ui_ask.py --bin DIR --apps DIR [--part picker|others] [--keep folder for the pictures]"""
import random, zipfile
from uikit import *

N = sd + '/roms/nes'; SV = sd + '/odroid/data/nes'; os.makedirs(N + '/Hacks/deep'); os.makedirs(SV); os.makedirs(sd + '/launcher')
games = ['Super_Mario Bros (U).nes', 'Zelda.nes', 'metroid.NES', 'Castle.nes', 'Bomber.nes', 'x' * 180 + '.nes', 'M\u00e9ga \u05d0.nes'] + [f'Game {i:03}.nes' for i in range(40)]
for g in games: open(N + '/' + g, 'wb').write(g.encode()[:9])
for g in ['readme.txt', '.hidden.nes', 'bios.nes']: open(N + '/' + g, 'w').write('x')
open(N + '/gamenames.txt', 'w').write('castle=Castlevania\r\nnothing\r\n=x\r\n'); open(N + '/Hacks/Odd.nes', 'w').write('o'); open(N + '/Hacks/deep/End.nes', 'w').write('e')
open(os.fsencode(N) + b'/bad\xff\xc3.nes', 'w').write('b')
big = random.Random(1).randbytes(40000) + bytes(i * i & 255 for i in range(700000))
with zipfile.ZipFile(N + '/Packed Game.zip', 'w', zipfile.ZIP_DEFLATED) as z: z.writestr('docs/info.txt', 'hi'); z.writestr('sub/Packed.nes', big)
with zipfile.ZipFile(N + '/Stored.zip', 'w') as z: z.writestr('a.nes', b'stored')
with zipfile.ZipFile(N + '/Papers.zip', 'w') as z: z.writestr('a.txt', b'no game')
d = bytearray(open(N + '/Packed Game.zip', 'rb').read()); d[5000] ^= 255; open(N + '/Damaged.zip', 'wb').write(d); open(N + '/Cut.zip', 'wb').write(d[:3000])
open(SV + '/Zelda.nes.sav', 'w').write('save'); open(SV + '/Bomber.nes.sav', 'w'); open(SV + '/Packed Game.nes.sav', 'w').write('s')
CV = sd + '/covers/nes'
def covers():                                            # pictures beside the list: right of it, by the name of the game's file
    shutil.copytree(os.path.dirname(os.path.abspath(__file__)) + '/covers', CV)
    open(CV + '/metroid.jpg', 'wb').write(open(CV + '/Zelda.jpg', 'rb').read()[:700]); open(CV + '/Stored.jpg', 'w').write('no picture at all')
    def on(name): return wait(lambda: f'(cover {name})' in screen())
    seen = []
    def red():                                           # the list tells of it a moment before it is drawn
        s = shot('cover'); k = s[0] / 1280; seen[:] = [s[2](int(1050 * k), int(366 * k))]; return all(abs(a - b) < 6 for a, b in zip(seen[0], (200, 40, 40)))
    F = N + '/First'; os.makedirs(F); open(F + '/Zelda.nes', 'w').write('x'); r = pick(F, '.nes'); on('Zelda 380x296')
    check('the first cover of all is drawn before any button', wait(red), seen); pad('B'); r.end(); shutil.rmtree(F)
    r = pick(); check('no cover on a folder', '(cover' not in screen(), screen())
    to('zelda'); check('the cover of the game, made to fit', on('Zelda 380x296'), screen())
    check('right of the list, in its colours', wait(red), seen)
    key(0x4C); to('castlevania'); check('a tall PNG', on('Castle 188x564'), screen()); key(0x4C); to('packed'); check('a large photo', on('Packed Game 380x253'), screen())
    key(0x4C); to('bomber'); check('a small one is not blown up', on('Bomber 64x64'), screen()); key(0x4C); to('super mario'); check('a grey JPEG', on('Super_Mario Bros (U) 80x50'), screen())
    for n in ('stored', 'papers', 'x' * 20): key(0x4C); to(n); check(f'none, or a bad one: nothing is shown ({n})', wait(lambda: '(cover' not in screen()), screen())
    key(0x4C); to('metroid'); time.sleep(0.4); check('a cut file does no harm', where() == 'pick'); key(0x4C)
    to('zelda'); on('Zelda 380x296'); key(0x4C); pad('Y'); check('the keyboard takes its place', '(cover' not in screen()); pad('Y'); check('and gives it back', on('Zelda 380x296'), screen())
    pad('X'); wait(lambda: '(favorite)' in screen()); check('it stays while the list is made again', on('Zelda 380x296')); pad('X'); wait(lambda: '(favorite)' not in screen())
    to('hacks'); pad('A'); wait(lambda: 'Browse test/Hacks' in screen()); pad('DOWN'); check('a game in a folder has it too', on('Odd 90x60'), screen()); pad('B'); wait(lambda: ring() == 'Hacks')
    ctl('input', 'pad', 1, hex(1 << BTN['DOWN'])); time.sleep(1.5); ctl('input', 'pad', 1, '0'); time.sleep(0.5); check('running through the list', where() == 'pick'); pad('B'); r.end()
    r = pick(C, '.cue,.m3u,.bin'); check('a system without covers', '(cover' not in screen()); pad('B'); r.end(); shutil.rmtree(sd + '/covers')
C = sd + '/roms/cd'; os.makedirs(C)
for f in ['Disc.bin', 'Track 2.bin', 'Alone.bin', 'One.cue', 'Two.cue']: open(C + '/' + f, 'w').write('x')
open(C + '/Disc.cue', 'w').write('FILE "Track 2.bin" BINARY\n'); open(C + '/All.m3u', 'w').write('#x\nOne.cue\nsub\\Two.cue \n')
for x in ('uitest', 'browse_test', 'hello', 'selftest'): install(x, x)

class Run:                                               # an app started from a PC; its lines come here
    def __init__(s, app, *args): s.p = subprocess.Popen([a.bin + '/lx-ctl', '-s', tmp + '/s', 'run', sd + '/apps/' + app + '/' + app + '.papp', *args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding='utf-8', errors='replace')
    def end(s):
        try: return s.p.communicate(timeout=8)[0]
        except subprocess.TimeoutExpired: ctl('stop', 200); return 'HUNG ' + s.p.communicate()[0]
def pick(*args):
    r = Run('browse_test', *(args or (N, '.nes', SV))); wait(lambda: where() == 'pick'); return r
def pos(): m = re.search(r'^(\d+) / (\d+)$', screen(), re.M); return (int(m.group(1)), int(m.group(2))) if m else (0, 0)
def to(name):                                           # by typing, as with a real keyboard
    key(0x4C); typed(name.lower()); return wait(lambda: name.lower() in (ring() or '').lower())
def box(): return wait(lambda: where() == 'box')
def listed(p): return open(sd + '/launcher/' + p).read().split('\n')[:-1]
def picker():
    r = pick(); time.sleep(0.05); s = shot('pick')
    total = len(games) + 1 + 6 + 1                      # with the bad name, the zips and bios.nes; and the folder
    check('the picker shows the games', pos() == (1, total) and 'Browse test' in screen(), pos()); check('folders first, then by name', ring() == 'Hacks', ring())
    check('it covers the whole screen', s[2](1900, 1070) != (0, 0, 0) and s[2](300, 1000)[0] < 40, s[2](1900, 1070))
    pad('UP'); check('up from the first: the last', pos()[0] == total); pad('DOWN'); pad('RIGHT', 'R2'); check('pages', pos()[0] == 27, pos()); pad('L2', 'LEFT'); check('and back', pos()[0] == 1)
    ctl('input', 'pad', 1, hex(1 << BTN['DOWN'])); time.sleep(0.9); ctl('input', 'pad', 1, '0'); check('held down it runs through the list', 6 <= pos()[0] <= 14, pos())
    check('names are made readable', to('super mario') and ring() == 'Super Mario Bros (U)', ring()); check('and come from gamenames.txt', to('castlevania'), ring()); shot('pick-search')
    pad('B'); check('B leaves the search, not the list', where() == 'pick' and pos()[1] == total, pos())
    pad('Y'); check('Y: a keyboard on the screen', '[' in screen()); pad('RIGHT', 'RIGHT', 'A'); shot('pick-kb'); check('it searches', pos()[1] < total, pos()); pad('START'); pad('B')
    check('X makes a favorite', to('zelda') and (pad('X'), wait(lambda: os.path.exists(sd + '/launcher/favorites.txt')))[1] and listed('favorites.txt') == [N + '/Zelda.nes'])
    wait(lambda: '(favorite)' in screen()); shot('pick-fav'); key(0x4C); pad('R1'); check('R1: the favorites', wait(lambda: pos() == (1, 1)) and ring() == '(favorite) (save) Zelda', screen()); pad('R1'); check('nothing played yet', wait(lambda: 'Nothing played' in screen())); pad('R1'); wait(lambda: pos()[1] == total)
    to('hacks'); pad('A'); check('A opens a folder', wait(lambda: 'Browse test/Hacks' in screen()) and pos() == (1, 2), screen()); pad('A'); wait(lambda: 'Hacks/deep' in screen()); pad('B'); wait(lambda: pos() == (1, 2)); check('B goes up, to where it was', ring() == 'deep'); pad('B')
    check('and again', wait(lambda: pos()[1] == total) and ring() == 'Hacks')
    to('zelda'); pad('A'); check('a game with a save: Resume first', box() and ring() == 'Resume' and 'Restart' in screen() and 'Remove from favorites' in screen(), screen()); shot('pick-menu')
    go('Delete save', 'DOWN'); pad('A'); check('deleting a save asks', wait(lambda: 'Delete the save?' in screen()) and ring() == 'No'); pad('A'); wait(lambda: 'Resume' in screen()); check('No keeps it', os.path.exists(SV + '/Zelda.nes.sav'))
    pad('A'); check('the choice is told to the app, and the app shows its message', wait(lambda: 'resume' in screen()) and box()); shot('pick-message'); pad('A'); o = r.end()
    check('path and save go to the app', f"resume after" in o and f"'{N}/Zelda.nes' save '{SV}/Zelda.nes.sav'" in o and 'exit 2' in o, o); check('it is in Recent', listed('recent.txt') == [N + '/Zelda.nes'])
    r = pick(); check('the next time it starts there', ring().endswith('Zelda'), ring()); to('packed'); pad('START'); check('START runs at once', wait(lambda: 'resume' in screen())); key(0x28); o = r.end()
    check('a zipped game goes by its own name', f"'{N}/Packed Game.nes' save '{SV}/Packed Game.nes.sav'" in o, o); check('Recent keeps the zip', listed('recent.txt')[0] == N + '/Packed Game.zip')
    r = pick(); to('papers'); pad('START'); check('a zip without a game says so', wait(lambda: 'No game inside' in screen())); pad('A'); wait(lambda: where() == 'pick')
    to('bomber'); pad('A'); check('an empty save is none', box() and ring() == 'Run'); go('Add to favorites', 'DOWN'); pad('A'); check('favorite from the menu', wait(lambda: 'Remove from' in screen()) and len(listed('favorites.txt')) == 2); pad('B'); wait(lambda: where() == 'pick')
    to('bad'); pad('START'); wait(lambda: where() == 'box'); pad('A'); o = r.end(); check('a name that is not UTF-8 can be opened', 'run after' in o, o)
    r = pick(N, '.nes', sd + '/new/saves'); to('zelda'); pad('START'); box(); pad('A'); r.end(); check('the folder for saves is made', os.path.isdir(sd + '/new/saves'))
    r = pick(); pad('B', 'B'); o = r.end(); check('B at the top: cancel', 'cancel' in o and 'exit 0' in o, o)
    r = pick(); pad('HOME'); check('HOME over the picker', where() == 'menu'); shot('pick-home'); pad('HOME'); check('and back in it', where() == 'pick' and pos()[1] == total); pad('DOWN'); x = pos()[0]; pad('DOWN'); check('it still listens', pos()[0] == x + 1)
    pad('HOME'); go('Quit to home', 'DOWN'); pad('A'); o = r.end(); check('Quit from there', 'HUNG' not in o and wait(lambda: where() == 'home'), o)
    r = pick(); ctl('stop', 2000); o = r.end(); check('asked to end, the picker returns', 'cancel' in o and 'signal 0' in o, o)
    r = pick(C, '.cue,.m3u,.bin'); check('discs and tracks of one game are one line', pos()[1] == 3 and all(n in screen() for n in ('All', 'Alone', 'Disc')), screen()); pad('B'); r.end()
    r = pick(sd + '/roms/none', '.gb'); check('an empty folder says where the files go', 'No files here' in screen() and 'roms/none' in screen()); shot('pick-none'); pad('X', 'A', 'Y', 'Y'); pad('B'); r.end()
    r = pick(); ctl('input', 'mouse', -3000, -3000, 0, 0); ctl('input', 'mouse', 450, 420, 0, 0); ctl('input', 'mouse', 0, 0, 0, 1); ctl('input', 'mouse', 0, 0, 0, 0); y = pos()[0]; ctl('input', 'mouse', 0, 0, -2, 0); check('the mouse picks a row, the wheel moves', y > 1 and pos()[0] == y + 6, (y, pos())); pad('B'); r.end()
    open(sd + '/launcher/recent.txt', 'w').write('\n'.join([N + '/gone.nes', '', N + '/Hacks/deep/End.nes', '/etc/passwd']) + '\n'); r = pick(); check('a list with what is gone', where() == 'pick'); pad('B', 'B', 'B', 'B'); r.end()
def others():
    r = Run('uitest', 'menu'); check('a menu over the picture', box() and ring() == 'Load state' and 'eighth' not in screen(), screen()); time.sleep(0.1); m = shot('ask-menu'); check('the picture is behind it', m[2](300, 60)[0] > 60 and m[2](300, 60)[1] < 20, m[2](300, 60))
    pad('DOWN', 'A'); wait(lambda: 'Second' in screen()); check('a bad start entry: the first', ring() == 'Continue'); pad('B'); o = r.end(); check('what was chosen', 'menu 3' in o and 'menu -1' in o, o)
    r = Run('uitest', 'message'); box(); pad('DOWN', 'DOWN'); shot('ask-long'); pad('A'); check('messages', wait(lambda: 'Short' in screen())); shot('ask-message'); ctl('input', 'pad', 1, '1'); o = r.end(); check('the button that closed it is not for the app', 'message done' in o and 'held 0 events 0' in o, o); ctl('input', 'pad', 1, '0')
    r = Run('uitest', 'volume'); check('volume', wait(lambda: where() == 'volume')); pad('LEFT', 'LEFT', 'DOWN'); time.sleep(0.05); shot('ask-volume'); check('the volume is shown', '85%' in screen()); pad('Y'); o = r.end(); check('and told', 'volume 85' in o, o)
    r = Run('uitest', 'volume'); t = time.time(); o = r.end(); check('it goes by itself', 'volume 85' in o and 2.5 < time.time() - t < 5, o)
    o = Run('uitest', 'wifi').end(); check('Wi-Fi is not there yet; the Store wants an id', re.search(r'wifi -12 store (-\d+) \1$', o, re.M) and 'store -12' not in o, o)

    o = Run('uitest', 'open', 'test.ui', 'wifi').end(); check('one app opens another by its id', 'open 0 again -4' in o and 'args 1 wifi' in o and 'exit 0' in o, o)
    o = Run('uitest', 'open', sd + '/apps/hello/hello.papp').end(); check('and by its path', 'open 0' in o and 'exit 0' in o, o)
    for t, e in (('emu.none', -16), ('/etc/passwd', -11), (sd + '/apps/../x.papp', -11), (sd + '/apps/no/no.papp', -16), ('a b', -11)): o = Run('uitest', 'open', t).end(); check(f'{t}: no', f'open {e} ' in o and 'exit 3' in o, o)
    o = Run('uitest', 'back', 'test.ui', 'wifi').end(); check('and comes back', o.index('args 1 wifi') < o.index('args 1 returned') and 'exit 0' in o, o)
    open(sd + '/apps/uitest/bad.papp', 'w').write('no'); o = Run('uitest', 'back', sd + '/apps/uitest/bad.papp', 'x').end(); check('also when the other cannot start', 'args 1 returned' in o, o)
    o = Run('uitest', 'back', 'test.ui', 'nothing').end(); check('no loop', o.count('args') == 3, o)
    install('hello', 'late'); open(sd + '/apps/late/x', 'w'); r = Run('uitest', 'open', 'test.nothere'); check('a target that is not there, while the card changes', 'open -16' in r.end())

    def crc(b):
        s = 0
        for x in b: s = (s * 31 + x) & 0xffffffff
        return s
    o = Run('uitest', 'read', N + '/Packed Game.nes').end(); check('a zipped file is read under its own name', f'read {len(big)} sum {crc(big)} stat 0 size {len(big)}' in o, o)
    o = Run('uitest', 'read', N + '/Stored.nes').end(); check('also one stored as it is', f'read 6 sum {crc(b"stored")}' in o, o)
    for z in ('Damaged', 'Cut', 'Papers', 'Nothing'): o = Run('uitest', 'read', N + '/' + z + '.nes').end(); check(z + '.zip: no file, no crash', 'read 0 ' in o and 'signal 0' in o, o)
try:
    start()
    if a.part in (None, 'covers'): covers()
    if a.part in (None, 'picker'): picker()
    if a.part in (None, 'others'): others()
finally: finish()
sys.exit(bool(failed))
