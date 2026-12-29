#!/usr/bin/env python3
"""The processor's clock as apps ask for it, and the speed display over an app. The kernel's files are ours: --sys.
  ui_clock.py --bin DIR --apps DIR [--keep folder for the pictures]"""
import shutil, signal
from uikit import *
import uikit
for n in ('fast', 'steady', 'hello', 'gfx_demo'): install(n, n)
CPU = tmp + '/sys/devices/system/cpu/cpufreq'; GPU = tmp + '/sys/class/devfreq/ff700000.gpu'; os.makedirs(GPU)
def put(f, v): open(f, 'w').write(f'{v}\n')
for n, lo, hi, left in (('policy0', 408000, 1800000, 408000), ('policy4', 600000, 2200000, 2200000)):       # small cores, and big ones that a killed launcher left at full speed
    os.makedirs(f'{CPU}/{n}'); put(f'{CPU}/{n}/cpuinfo_min_freq', lo); put(f'{CPU}/{n}/cpuinfo_max_freq', hi); put(f'{CPU}/{n}/scaling_min_freq', left); put(f'{CPU}/{n}/scaling_cur_freq', hi - 200000)
for n, cpus, first, midr in (('policy0', '0 1 2 3', 0, '0x00000000412fd050'), ('policy4', '4 5', 4, '0x00000000414fd0b1')):
    d = f'{tmp}/sys/devices/system/cpu/cpu{first}/regs/identification'; os.makedirs(d); put(d + '/midr_el1', midr); put(f'{CPU}/{n}/related_cpus', cpus)
open(data + '/launcher.conf', 'w').write('volume 100\nhidden 0\n'); put(GPU + '/cur_freq', 600000000); uikit.extra += ['--sys', tmp + '/sys']
def least(): return [int(open(f'{CPU}/{n}/scaling_min_freq').read() or 0) for n in ('policy0', 'policy4')]
AUTO = [408000, 600000]; FULL = [408000, 2200000]; STEADY = [408000, 1200000]
def run(n): return subprocess.Popen([a.bin + '/lx-ctl', '-s', tmp + '/s', 'run', f'{sd}/apps/{n}/{n}.papp'], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
def pid(): return int(re.search(r'pid (\d+)', ctl('status')).group(1))
def frames(): return int(re.search(r'frames (\d+)', ctl('status')).group(1))
def over(): m = re.search(r'^over the app: (.*)$', screen(), re.M); return m and m.group(1)
def up(): return wait(lambda: running() and 'visible app' in ctl('status'))
try:
    start(); check('both kinds of cores on the home screen', wait(lambda: '2x A76 2000 + 4x A55 1600 MHz' in screen()), screen()); shot('home')
    check('what a killed launcher left behind is put right', least() == AUTO and 'clock auto' in ctl('status'), least())
    r = run('fast'); check('an app that asks for full speed gets it, on the fast cores only', wait(lambda: least() == FULL) and 'clock full' in ctl('status'), least()); up()
    pad('HOME'); check('not while the HOME menu is over it', where() == 'menu' and least() == AUTO, least())
    pad('A'); check('again when it goes on', wait(lambda: not over() and least() == FULL), least())
    check('no speed display unless it is asked for', over() is None)
    pad('HOME'); go('Quit to home', 'DOWN'); pad('A'); check('back to normal when it ends', wait(lambda: not running()) and least() == AUTO, least()); r.wait(5)
    r = run('fast'); wait(lambda: least() == FULL); os.kill(pid(), signal.SIGKILL); check('and when it is killed', wait(lambda: not running()) and least() == AUTO, least()); r.wait(5)
    r = run('steady'); check('steady is what the board says', wait(lambda: least() == STEADY) and 'clock steady' in ctl('status'), least()); ctl('stop', 500); wait(lambda: not running()); r.wait(5)
    r = run('gfx_demo'); up(); check('an app that asks for nothing changes nothing', least() == AUTO and 'clock auto' in ctl('status'), least())
    time.sleep(0.3); before = shot('without')[2](1300, 20); ctl('stop', 500); wait(lambda: not running()); r.wait(5)

    go('Search apps'); go(''); pad('RIGHT', 'A'); check('settings', where() == 'settings')
    for _ in range(4): pad('DOWN')
    check('the switch is there', re.search(r'Speed display\n.*\n> ?\(off\)', screen()), ring()); pad('A'); check('and can be switched on', ring() == '(on)'); check('and in the settings', '2x A76 up to 2200 MHz + 4x A55 up to 1800 MHz' in screen(), screen()); shot('settings-meter')
    pad('B'); check('it is kept', wait(lambda: 'meter 1' in open(data + '/launcher.conf').read())); check('it is not over the home screen', over() is None)
    r = run('gfx_demo'); up(); check('clocks and pictures over an app', wait(lambda: re.fullmatch(r'A76 2000, A55 1600 MHz, GPU 600 MHz, \d+ FPS', over() or '')), over()); time.sleep(1.2)
    n, t = frames(), time.time(); time.sleep(2); fps = (frames() - n) / (time.time() - t); m = int(re.search(r'(\d+) FPS', over()).group(1)); check('the number is right', abs(m - fps) < 6, (m, fps))
    s = shot('meter'); check('it is in its corner, and one can see through', s[2](1300, 20) != before or sum(before) == 0, (before, s[2](1300, 20)))
    put(GPU + '/cur_freq', 800000000); check('it follows', wait(lambda: 'GPU 800' in (over() or ''), 3), over())
    pad('HOME'); time.sleep(0.1); g = shot('menu'); check('the HOME menu has the whole screen', over() is None and where() == 'menu' and sum(g[2](960, 300)) != sum(s[2](960, 300)))
    pad('A'); check('and gives it back', wait(lambda: over() is not None and where() == 'home')); time.sleep(0.2); h = shot('again'); check('without a trace of the menu', sum(abs(p - q) for p, q in zip(h[2](500, 900), s[2](500, 900))) < 60)
    ctl('stop', 500); check('gone with the app', wait(lambda: not running()) and over() is None); r.wait(5)
    r = run('gfx_demo'); up(); os.unlink(GPU + '/cur_freq'); check('a clock that cannot be read', wait(lambda: 'GPU --' in (over() or ''), 3), over()); ctl('stop', 500); r.wait(5)
    stop(); start(); r = run('gfx_demo'); up(); check('still on after a restart', wait(lambda: over() is not None)); ctl('stop', 500); r.wait(5)
    stop(); shutil.rmtree(CPU + '/policy0'); start(); check('one kind of core: as before', wait(lambda: '2000 MHz x' in screen()), screen()); r = run('gfx_demo'); up()
    check('and so over an app', wait(lambda: (over() or '').startswith('CPU 2000 MHz, GPU')), over()); shot('meter-one'); ctl('stop', 500); r.wait(5)
finally: finish()
sys.exit(bool(failed))
