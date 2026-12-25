"""Settings -> Bluetooth, with a stand-in for BlueZ on a bus of its own. python3 tests/ui_bt.py --bin build/pc --apps build/apps-pc"""
import uikit
from uikit import *
if not os.path.exists(a.bin + '/lx-bt') or not shutil.which('dbus-daemon') or subprocess.run(['/usr/bin/python3', '-c', 'import dbus, gi'], stderr=subprocess.DEVNULL).returncode: print('SKIP Bluetooth: needs dbus headers, dbus-daemon, python3-dbus and python3-gi'); sys.exit(0)
open(tmp + '/bus.conf', 'w').write(f'<busconfig><type>system</type><listen>unix:path={tmp}/bus</listen><policy context="default"><allow send_destination="*" eavesdrop="true"/><allow eavesdrop="true"/><allow own="*"/><allow user="*"/></policy></busconfig>')
os.environ['DBUS_SYSTEM_BUS_ADDRESS'] = f'unix:path={tmp}/bus'; open(tmp + '/home.txt', 'w').write('SBC Launcher\n192.0.2.7\nDevLink PIN 123456\n'); install('hello', 'hello'); open(tmp + '/bz.log', 'w')
said = lambda: open(tmp + '/bz.log').read(); helpers = lambda: subprocess.run(['pgrep', '-P', str(uikit.core.pid), 'lx-bt'], stdout=subprocess.PIPE).stdout
bus = bz = None; start()
try:
    go('Search apps'); go(''); pad('RIGHT', 'A'); check('no Bluetooth: it says so', wait(lambda: screen().count('Not available') == 2)); pad('B')
    bus = subprocess.Popen(['dbus-daemon', '--nofork', '--config-file', tmp + '/bus.conf']); wait(lambda: os.path.exists(tmp + '/bus')); bz = subprocess.Popen(['/usr/bin/python3', here + '/fake_bluez.py', tmp + '/bz.log'])
    time.sleep(0.5); go('Search apps'); go(''); pad('RIGHT', 'A'); check('found when it comes', wait(lambda: 'Nothing connected' in screen(), 8)); check('the settings do not look for devices', 'scan 1' not in said()); go('Nothing connected', 'DOWN'); pad('A')
    check('what can be used here, the known one first', wait(lambda: 'Small pad' in screen()) and re.findall(r'^(?:> )?(Old pad|Wireless Controller|Keys|A phone|Stranger|Small pad)$', screen(), re.M) == ['Old pad', 'Wireless Controller', 'Keys', 'Stranger', 'Small pad']); shot('bt')
    go('Wireless Controller', 'DOWN'); pad('A'); check('a controller is paired and connected', wait(lambda: 'Connected' in screen()) and wait(lambda: 'connect Wireless Controller' in said()) and 'Trusted True' in said(), said()); check('and nobody else', 'STRANGER' not in said() and 'refused' not in said(), said())
    check('it does not look around meanwhile', re.search('scan 0\n(.*\n)*pair Wireless', said()), said()); check('but goes on after', wait(lambda: said().rstrip().split('\n')[-1] == 'scan 1'), said()); check('the ring stays on it', ring() == 'Wireless Controller', ring()); shot('bt-on')
    go('Keys', 'DOWN'); pad('A'); check('a keyboard: what to type on it', wait(lambda: 'press Enter: 004711' in screen())); shot('bt-key'); check('then it is connected', wait(lambda: screen().count('Connected') == 2) and '004711' not in screen())
    go('Stranger', 'DOWN'); pad('A'); check('one that refuses', wait(lambda: 'It refused' in screen())); pad('B'); check('B: the settings, with how many', where() == 'settings' and wait(lambda: '2 connected' in screen())); pad('A')
    wait(lambda: 'Old pad' in screen()); go('Old pad', 'DOWN'); pad('A'); check('a known one', where() == 'box' and 'by itself' in screen() and ring() == 'Connect'); pad('A'); check('connects without pairing', wait(lambda: screen().count('Connected') == 3) and 'pair Old' not in said())
    go('Keys', 'DOWN'); pad('A'); go('Forget', 'DOWN'); pad('A'); check('forgotten', wait(lambda: 'remove Keys' in said() and '\nKeys' not in screen().replace('> ', '')), said())
    bz.kill(); bz.wait(); check('BlueZ ends: it says so', wait(lambda: 'not available' in screen())); bz = subprocess.Popen(['/usr/bin/python3', here + '/fake_bluez.py', tmp + '/bz.log']); check('and finds it again', wait(lambda: 'Wireless Controller' in screen(), 8))
    pad('B', 'B'); check('on the home screen the helper is gone', where() == 'home' and wait(lambda: not helpers()), helpers()); check('and it stopped looking', wait(lambda: said().rstrip().split('\n')[-1] == 'scan 0'), said())
finally:
    for q in (bz, bus): q and q.kill()
    finish()
sys.exit(bool(failed))
