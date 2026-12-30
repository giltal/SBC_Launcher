"""lx-panel, the page of the small LCD, without one: python3 tests/panel.py <folder of the programs> <folder of the apps> [<folder for the pictures>]"""
import os, struct, subprocess, sys, tempfile
b, apps = map(os.path.abspath, sys.argv[1:3]); keep = os.path.abspath(sys.argv[3]) if len(sys.argv) > 3 else None; bad = []
def check(name, ok, detail=''):
    print(('PASS ' if ok else 'FAIL ') + 'status LCD: ' + name + ('' if ok else f'\n{detail}')); ok or bad.append(name)
with tempfile.TemporaryDirectory() as t:
    sd = t + '/sd'; proc = t + '/root/proc'; cpu = t + '/root/sys/devices/system/cpu/cpu0/cpufreq'; hot = t + '/root/sys/class/thermal/thermal_zone0'
    for d in (proc + '/7', proc + '/812', cpu, hot, sd + '/launcher', sd + '/roms/snes', sd + '/roms/arcade', sd + '/covers/snes', sd + '/apps'): os.makedirs(d)
    put = lambda f, d: open(f, 'wb').write(d if isinstance(d, bytes) else d.encode())
    put(proc + '/uptime', '3725.31 9000.00\n'); put(cpu + '/scaling_cur_freq', '1800000\n'); put(hot + '/temp', '56480\n'); put(proc + '/7/cmdline', b'/usr/sbin/lx-core\0--profile\0lx-run\0')
    stat = lambda t, *busy: put(proc + '/stat', 'cpu  %d 0 0 %d 0 0 0 0\n' % (sum(busy), 4 * t - sum(busy)) + ''.join('cpu%d %d 0 0 %d 0 0 0 0\n' % (i, x, t - x) for i, x in enumerate(busy)) + 'intr 1\n')
    stat(0, 0, 0, 0, 0)
    # lx-scan stands in as a program that says what it was asked for, and answers with a red picture of 80 x 60
    put(t + '/scan', '#!/bin/sh\necho "$@" >> %s/asked\n[ "$1" = --cover ] && [ -f "$2.jpg" ] && cat %s/cover\n' % (t, t)); os.chmod(t + '/scan', 0o755); put(t + '/cover', struct.pack('<III', 0x3152564C, 80, 60) + b'\x20\x20\xE0\xFF' * 4800)
    def page(name, between=lambda: None, ip='192.168.1.40', scan=t + '/scan'):
        os.path.exists(proc + '/stat') and stat(100, 0, 0, 0, 0); p = subprocess.Popen([b + '/lx-panel', '--ppm', t + '/p', '--root', t + '/root', '--sd', sd, '--scan', scan, '--ip', ip], stdin=subprocess.PIPE, stdout=subprocess.PIPE); p.stdout.readline(); os.path.exists(proc + '/stat') and stat(200, 38, 97, 12, 5); between(); p.communicate(b'\n', 20)
        d = open(t + '/p', 'rb').read() if p.returncode == 0 else b''; keep and put(f'{keep}/panel-{name}.ppm', d); return d[15:] if d.startswith(b'P6\n320 240\n255\n') and len(d) == 15 + 320 * 240 * 3 else b''
    at = lambda d, x, y: tuple(d[(y * 320 + x) * 3:][:3]); area = lambda d, x, y, w, h: b''.join(d[((y + j) * 320 + x) * 3:][:w * 3] for j in range(h))
    recent = lambda *l: (put(sd + '/launcher/new', ''.join(x + '\n' for x in l)), os.replace(sd + '/launcher/new', sd + '/launcher/recent.txt')); recent(sd + '/roms/snes/Old Game.sfc')
    menu = page('menu', lambda: stat(200, 10, 100, 40, 0)); check('a page when nothing runs', menu and not os.path.exists(t + '/asked'))
    check('a full core shows, the others are lower', [at(menu, 10 + i * 77 + 60, 215) for i in range(4)] == [(0x16, 0x24, 0x3D), (0xFF, 0x6B, 0x6B), (0x16, 0x24, 0x3D), (0x16, 0x24, 0x3D)] and at(menu, 12, 215) == (0x3B, 0xC9, 0xF5))
    run = lambda *w: put(proc + '/812/cmdline', b'\0'.join(x.encode() for x in w) + b'\0'); app = apps + '/hello.papp'; run('lx-run', app); a = page('app')
    check('an app: its name, and no game of an earlier one', a and a != menu and not os.path.exists(t + '/asked') and area(a, 10, 46, 300, 100) != area(menu, 10, 46, 300, 100))
    put(sd + '/covers/snes/Super_Mario World (U).jpg', b'x'); g = page('game', lambda: recent(sd + '/roms/snes/Super_Mario World (U).sfc', sd + '/roms/snes/Old Game.sfc'))
    asked = open(t + '/asked').read().split('\n')[-2] if os.path.exists(t + '/asked') else ''; check('a game is picked: its cover, asked for as agreed', asked == f'--cover {sd}/covers/snes/Super_Mario World (U) 90 100' and at(g, 55, 96) == (0xE0, 0x20, 0x20) and at(g, 55, 60) == (5, 10, 20), asked)
    put(sd + '/roms/arcade/gamenames.txt', 'mslug2=Metal Slug 2\nmslug=Metal Slug - Super Vehicle-001 and a name that is far too long for three lines beside a cover\n'); n = page('arcade', lambda: recent(sd + '/roms/arcade/mslug.zip')); check('no cover: the text takes its place', n and at(n, 55, 96) != (0xE0, 0x20, 0x20))
    u = page('arcade2', lambda: recent(sd + '/roms/arcade/mslug2.zip')); check('arcade games have their real names', u and u != n)
    run('lx-run', app, sd + '/roms/snes/Super_Mario World (U).sfc', 'resume'); check('a game given on the command line', at(page('arg'), 55, 96) == (0xE0, 0x20, 0x20))
    run('/usr/libexec/lx-run', app); put(t + '/cover', struct.pack('<III', 0x3152564C, 9000, 9000) + b'x' * 100); check('a cover that is not what was asked for is left out', page('bad', lambda: recent(sd + '/roms/snes/Super_Mario World (U).sfc')) and True)
    check('without lx-scan', bool(page('noscan', lambda: recent(sd + '/roms/snes/Super_Mario World (U).sfc'), scan='/none'))); check('letters that are not in the font', bool(page('odd', lambda: recent(sd + '/roms/snes/\u05e9\u05dc\u05d5\u05dd Pok\u00e9mon.sfc'))))
    # with the launcher's own reader and pictures, where it can read covers
    here = os.path.dirname(os.path.abspath(__file__)); pic = f'{here}/covers/Zelda'
    if os.path.exists(pic + '.jpg') and subprocess.run([b + '/lx-scan', '--cover', pic, '90', '100'], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL).stdout[:4] == struct.pack('<I', 0x3152564C):
        put(sd + '/covers/snes/Zelda.jpg', open(pic + '.jpg', 'rb').read()); z = page('real', lambda: recent(sd + '/roms/snes/Zelda.sfc'), scan=b + '/lx-scan'); check('a real cover, through lx-scan', z and all(max(abs(a - b) for a, b in zip(at(z, *q), (200, 40, 40))) < 12 for q in ((11, 62), (55, 96), (98, 130))) and at(z, 55, 58) == (5, 10, 20) == at(z, 55, 135), str(at(z, 55, 96) if z else ''))      # 512 x 400, red
    else: print('SKIP status LCD: a real cover: this lx-scan reads none')
    os.unlink(hot + '/temp'); os.unlink(cpu + '/scaling_cur_freq'); os.unlink(proc + '/stat'); check('a board that tells nothing', bool(page('nothing')))
sys.exit(bool(bad))
