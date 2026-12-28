"""The setup of a new system, with stand-ins for BlueZ, wpa_supplicant, lx-update and lx-store.
python3 tests/ui_setup.py --part setup|setup2|setup3|nopad --bin build/pc --apps build/apps-pc      setup: from a new card to the end, with a controller over Bluetooth; setup2: everything else; setup3: a controller that comes after a minute; nopad: a launcher in use that has no controller"""
import uikit
from uikit import *
part = a.part or 'setup'; card_txt = tmp + '/card.txt'; done = data + '/setup.txt'; home = tmp + '/home.txt'
def write(p, t): open(p + '.new', 'w').write(t); os.replace(p + '.new', p)
def tool(name, text): write(f'{tmp}/{name}', '#!/usr/bin/env python3\n' + text); os.chmod(f'{tmp}/{name}', 0o755); return f'{tmp}/{name}'
card_is = lambda t: write(card_txt, t + '\n'); says = lambda t, s=6: wait(lambda: t in screen(), s); kept = lambda: open(done).read() if os.path.exists(done) else ''
step = lambda n, s=6: says(f'Setup  {n} / 11', s)
write(home, 'SBC Launcher\nno network yet\nDevLink PIN 123456\n')
upd = tool('lx-update', f'''import sys, time
open('{tmp}/asked', 'a').write(sys.argv[1] + '\\n'); say = lambda t: print(t, flush=True); say('V 2026.12.28-0146\\t')
if sys.argv[1] == 'check': say(open('{tmp}/offer').read().strip())
else:
    for p in (10, 60): say(f'P {{p}}'); time.sleep(0.5)
    say('D')
'''); write(tmp + '/offer', 'N')
shop = tool('lx-store', f'''import sys, os, shutil, time
say = lambda t: print(t, flush=True, file=os.fdopen(os.dup(0), 'w')); apps = [('demo.hello', 'hello', 'Hello', 'tools'), ('demo.bad', 'bad', 'Bad one', 'tools'), ('demo.gfx', 'gfx', 'Colours', 'games'), ('demo.uit', 'uit', 'Tester', 'tools')]
say('K 5')
for i, (d, f, n, c) in enumerate(apps): say('A ' + '\\t'.join((str(i), d, f, n, '1.0', c, str(1000000 * (i + 1)), '1', 'MIT', 'here', 'Text')))
say('E'); b = ''
while (r := os.read(0, 999)):
    b += r.decode()
    while '\\n' in b:
        l, b = b.split('\\n', 1); open('{tmp}/got', 'a').write(l + '\\n')
        if l[:3] != 'get': continue
        i = int(l[4:].split('\\t')[0]); time.sleep(0.2); say('P 50'); time.sleep(0.4)
        if i == 1 and not os.path.exists('{tmp}/good'): say('F It is damaged'); continue
        os.makedirs(f'{sd}/apps/' + apps[i][1], exist_ok=True); say('D')
''')
got = lambda: open(tmp + '/got').read() if os.path.exists(tmp + '/got') else ''
uikit.tail = ['--setup', card_txt, '--home-text', home, '--update', upd, '--store', shop, '--wifi', tmp + '/wpa', '--bt', a.bin + '/lx-bt']; procs = []
try:
    if part != 'setup2':
        bluez = os.path.exists(a.bin + '/lx-bt') and shutil.which('dbus-daemon') and not subprocess.run(['/usr/bin/python3', '-c', 'import dbus, gi'], stderr=subprocess.DEVNULL).returncode
        if bluez:
            open(tmp + '/bus.conf', 'w').write(f'<busconfig><type>system</type><listen>unix:path={tmp}/bus</listen><policy context="default"><allow send_destination="*" eavesdrop="true"/><allow eavesdrop="true"/><allow own="*"/><allow user="*"/></policy></busconfig>'); open(tmp + '/bz.log', 'w')
            os.environ['DBUS_SYSTEM_BUS_ADDRESS'] = f'unix:path={tmp}/bus'; procs.append(subprocess.Popen(['dbus-daemon', '--nofork', '--config-file', tmp + '/bus.conf'])); wait(lambda: os.path.exists(tmp + '/bus')); procs.append(subprocess.Popen(['/usr/bin/python3', here + '/fake_bluez.py', tmp + '/bz.log', {'setup': 'new', 'setup3': 'late', 'nopad': 'old'}[part]]))
        else: print('SKIP pairing: needs dbus headers, dbus-daemon, python3-dbus and python3-gi')
        bz = lambda: open(tmp + '/bz.log').read()
    if part == 'setup3' and bluez:       # on the board, 2026-12-28: its buttons came before the pairing was over, the setup went on and broke it off
        card_is('ready'); start(); check('it looks for a controller', says('Looking for a controller', 9)); check('one comes after a minute', wait(lambda: 'pair Slow pad' in bz(), 75), bz()); ctl('input', 'pad', 1, '0'); time.sleep(1)
        check('its buttons are there: the pairing is not broken off', 'Setup  2 / 11' in screen() and 'cancel' not in bz(), bz()); check('it ends well, then the buttons', says('Press any button on it') and 'connect Slow pad' in bz() and 'cancel' not in bz(), bz())
    elif part == 'nopad':                # the owner's board, 2026-12-28: no controller, and no way to the Bluetooth page
        write(data + '/launcher.conf', 'volume 40\n'); card_is('ready'); start(); ctl('input', 'pad', 1, '0'); time.sleep(11); check('with a controller nothing is asked', where() == 'home'); go('Search apps'); go(''); pad('RIGHT', 'A'); check('in the settings', where() == 'settings', where())
        ctl('input', 'pad', 1, 'off'); time.sleep(6); check('a short gap is no reason', where() == 'settings'); check('no controller: it says so and looks for one', says('Switch your controller on', 8) and where() == 'setup' and 'Setup ' not in screen()); shot('su-nopad')
        ctl('input', 'pad', 1, '0'); check('it comes back: on as before, no questions', wait(lambda: where() == 'settings')); ctl('input', 'pad', 1, 'off')
        if bluez:
            says('Switch your controller on', 14); check('one that is known but does not come any more is forgotten', wait(lambda: 'remove Old pad' in bz(), 25), bz()); check('and paired anew', wait(lambda: 'pair Old pad' in bz().split('remove')[-1] and 'connect Old pad' in bz().split('remove')[-1], 12), bz()); ctl('input', 'pad', 1, '0')
            check('then its buttons are asked for', says('Press any button on it')); go('PlayStation layout now'); time.sleep(0.3); key(0x28); check('and back to where it was', wait(lambda: where() == 'settings'), where()); ctl('input', 'pad', 1, 'off')
        check('again without one', says('Switch your controller on', 14)); key(0x28); check('a keyboard goes on without', where() == 'settings', where()); time.sleep(11.5); check('and is left alone', where() == 'settings')
        check('nothing was written about a setup', not kept(), kept())
    elif part == 'setup':
        procs.append(subprocess.Popen(['python3', here + '/fake_wpa.py', tmp + '/wpa', tmp + '/wpa.log']))
        start(); check('until the start-up scripts have looked, the home screen', where() == 'home')
        card_is('making'); check('a new system: the setup begins by itself', wait(lambda: where() == 'setup') and 'leave the power on' in screen()); time.sleep(0.3); shot('su-card'); check('it is kept that it has begun', kept().startswith('step'))
        card_is('ready'); ctl('card'); check('the card is ready', says('GB free')); check('there is a folder for each system', wait(lambda: os.path.isdir(sd + '/roms/snes') and os.path.isdir(sd + '/roms/quake')))
        check('no controller: it looks for one', says('Hold the pairing button', 8)); shot('su-find')
        if bluez:
            check('a controller in pairing mode is paired by itself', wait(lambda: 'connect Wireless Controller' in bz(), 12) and 'Trusted True' in bz(), bz()); check('and only that one', bz().count('\npair ') == 1 and 'STRANGER' not in bz(), bz()); check('it says so', says('Wireless Controller is connected'))
        ctl('input', 'pad', 1, '0'); check('then it asks for a press', says('Press any button on it') and re.search(r'^(30|29|28)$', screen(), re.M)); shot('su-pad')
        if bluez: check('and stops looking around', wait(lambda: bz().rstrip().split('\n')[-1] == 'scan 0'), bz())
        time.sleep(0.3); pad('X'); check('a press: its buttons, one by one', where() == 'map' and 'Press D-pad up' in screen()); order = ['UP', 'DOWN', 'LEFT', 'RIGHT', 'B', 'A', 'X', 'Y', 'L1', 'R1', 'L2', 'R2', 'SELECT', 'START']
        for b in order: ctl('input', 'pad', 1, hex(1 << BTN[b])); time.sleep(0.03); ctl('input', 'pad', 1, '0'); time.sleep(0.03)
        check('the last two are passed over, then the setup goes on', step(4, 15), kept()); mine = sd + '/config/gamepads_mine.txt'; check('the buttons are kept', wait(lambda: os.path.exists(mine) and 'A=B B=A' in open(mine).read())); shot('su-hello')
        ctl('card'); pad('A'); check('Start: the time zone', step(5)); pad('A'); check('a list of zones', where() == 'box'); go('Jerusalem', 'DOWN'); pad('A'); check('chosen, and the ring is on Next', wait(lambda: ring() == 'Next') and 'Jerusalem' in screen()); shot('su-zone'); pad('B'); check('B goes back', step(4)); pad('A'); step(5); go('Next', 'DOWN'); pad('A')
        check('the network', step(6) and 'Skip: no network' in screen()); pad('A'); check('its list', wait(lambda: where() == 'wifi') and says('Home net')); pad('B'); check('B: the setup again', wait(lambda: where() == 'setup')); pad('A'); says('Home net'); go('Home net', 'DOWN'); pad('A'); check('a password', where() == 'password'); typed('rightpass'); key(0x28)
        check('joined: back in the setup by itself', wait(lambda: where() == 'setup' and 'Connected to Home net' in screen(), 10)); shot('su-net'); write(home, 'SBC Launcher\n192.0.2.44\nDevLink PIN 123456\n'); wait(lambda: ring() == 'Next'); pad('A'); check('the clock', step(7) and re.search(r'^\d\d:\d\d$', screen(), re.M)); shot('su-clock')
        write(tmp + '/offer', 'O 2027.01.01-0000\tMany new things'); pad('A'); check('a newer system is offered', says('A newer system is out: 2027.01.01')); shot('su-sys'); pad('A'); check('it is installed', says('It starts when the board restarts', 8) and kept().startswith('step 7'), kept())
        stop(); write(tmp + '/offer', 'N'); start(); check('after the restart it goes on there', wait(lambda: where() == 'setup') and says('Hold the pairing button')); ctl('input', 'pad', 1, '0'); check('without asking for the buttons again', says('Pick what to get now', 10)); shot('su-pick')
        s = screen(); check('by category, the tools ticked', 'Tools (3)' in s and 'Games (1)' in s and 'Install 3, 7.0 MB' in s and ring() == 'Install 3, 7.0 MB'); go('Hello, Bad one, Tester', 'UP'); pad('UP'); go('Install 3, 7.0 MB', 'DOWN'); pad('A')
        check('they are installed one after another', says('1 of 3: Hello, 50%') and says('3 of 3: Tester')); shot('su-get'); check('one failed: it is named', says('These could not be installed: Bad one')); open(tmp + '/good', 'w'); pad('LEFT', 'A'); check('Try again: the list once more', says('Pick what to get now', 8), got())
        ctl('input', 'pad', 1, 'off'); check('the controller is gone: it looks for it again', says('Hold the pairing button', 9)); ctl('input', 'pad', 1, '0'); check('and goes on where it was', says('Pick what to get now')); pad('A'); check('all done', step(11, 12)); shot('su-done'); pad('A'); check('Finish: the home screen', wait(lambda: where() == 'home') and kept().startswith('done'), kept())
        stop(); start(); time.sleep(1); check('not again at the next start', where() == 'home'); ctl('input', 'pad', 1, '0'); go('Search apps'); go(''); pad('RIGHT', 'A'); go('Run setup'); pad('A'); check('Settings: Run setup', step(4) and 'Leave' in screen()); ctl('input', 'pad', 1, hex(1 << BTN['HOME'])); ctl('input', 'pad', 1, '0'); check('HOME does not end it', where() == 'setup'); pad('B'); check('B does', wait(lambda: where() == 'home') and kept().startswith('done'))
    elif part == 'setup2':
        write(data + '/launcher.conf', 'volume 40\n'); card_is('ready'); start(); time.sleep(0.8); check('a system in use before there was a setup: none', where() == 'home' and not kept()); stop(); os.unlink(data + '/launcher.conf')
        os.makedirs(sd + '/config'); write(sd + '/config/autostart.txt', sd + '/apps/hello/hello.papp\n'); install('hello', 'hello'); os.path.exists(tmp + '/once') and os.unlink(tmp + '/once'); card_is('failed The card cannot be written'); start(); check('the card failed: it says why', wait(lambda: where() == 'setup') and says('The card cannot be written') and ring() == 'Restart'); shot('su-bad')
        card_is('ready'); ctl('input', 'pad', 1, '0'); t = time.time(); check('a controller is there already: no search', says('Press any button on it')); check('an app for the start waits', not running())
        check('30 seconds without a press', step(4, 34) and 28 < time.time() - t < 34, time.time() - t); check('the usual layout: nothing of its own', not os.path.exists(sd + '/config/gamepads_mine.txt')); go('Skip setup'); pad('A'); check('Skip setup', wait(lambda: where() == 'home') and kept().startswith('skipped'), kept()); stop()
        os.unlink(done); write(sd + '/config/gamepads_mine.txt', '0000:0000 A=B B=A\n'); start(); ctl('input', 'pad', 1, '0'); check('a controller whose buttons were set before is not asked', step(4, 8), screen()); stop(); os.unlink(sd + '/config/gamepads_mine.txt')
        os.unlink(done); start(); ctl('input', 'pad', 1, '0'); says('Press any button on it'); time.sleep(0.4); ctl('input', 'pad', 1, '1'); time.sleep(0.05); ctl('input', 'pad', 1, '0'); wait(lambda: where() == 'map'); ctl('input', 'pad', 1, '1'); time.sleep(2.3); check('a held button stops the questions, not the setup', step(4), where()); ctl('input', 'pad', 1, '0'); ctl('input', 'pad', 1, 'off')
        check('no controller any more: it looks', says('Bluetooth', 9)); key(0x28); check('a keyboard can go on without', step(4) and ring() == 'Start'); time.sleep(5.5); check('and is not asked again', 'Setup  4 / 11' in screen()); key(0x28); step(5); go('Next', 'DOWN') if ring() != 'Next' else 0
        key(0x51); key(0x4F) if ring() != 'Next' else 0; check('the keys move the ring', ring() == 'Next', ring()); key(0x28); check('no network', step(6)); key(0x50); key(0x28); step(7); key(0x28); check('without one: no Store, straight to the end', step(11) and 'There is no network yet' in screen()); key(0x28); check('done', wait(lambda: where() == 'home') and kept().startswith('done'))
finally:
    for q in procs: q.kill()
    finish()
sys.exit(bool(failed))
