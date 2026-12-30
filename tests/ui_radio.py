"""Wi-Fi beside a Bluetooth pad, on boards where 2.4 GHz stops then: what is said and when. python3 tests/ui_radio.py --bin build/pc --apps build/apps-pc [--part told|quiet|other]"""
from uikit import *
import uikit
os.environ['LX_REMOTE_BT'] = '1'; NOTE = 'Bluetooth gamepad: Wi-Fi on 2.4 GHz'; part = a.part or 'told'; home = tmp + '/home.txt'
def text(ip): open(home + '.new', 'w').write(f'SBC Launcher\n{ip}\nDevLink PIN 123456\n'); os.rename(home + '.new', home)
def freq(f): open(tmp + '/wpa.freq', 'w').write(str(f))
text('192.0.2.44'); freq(2412); install('hello', 'hello')
air = subprocess.Popen([sys.executable, here + '/fake_wpa.py', tmp + '/wpa', tmp + '/wpa.log']); wait(lambda: os.path.exists(tmp + '/wpa/wlan0'))
said = lambda: open(tmp + '/wpa.log').read()
if part == 'other':                                      # the same on a board that does not have this
    p = subprocess.Popen; subprocess.Popen = lambda c, *r, **k: p([x.replace('rock2f.toml', 'a733.toml') if isinstance(x, str) else x for x in c], *r, **k)
def join():                                             # Settings -> Wi-Fi, the open network
    go('Search apps'); go(''); pad('RIGHT', 'A'); wait(lambda: 'Not connected' in screen() or 'Connected' in screen()); go('Not connected', 'DOWN'); pad('A'); wait(lambda: 'Choose a network' in screen()); go('Café', 'DOWN'); pad('A', 'A')
    return wait(lambda: 'Connected to Café' in screen())
def seen(t): return wait(lambda: NOTE in screen(), t)
start()
try:
    check('joined', join(), said()); on = part == 'told'
    if on:
        check('the Wi-Fi screen says it', wait(lambda: NOTE in screen(), 14)); shot('radio-wifi'); freq(5180); check('not on 5 GHz', wait(lambda: NOTE not in screen(), 16)); freq(2412); wait(lambda: NOTE in screen(), 16)
        pad('B', 'B'); check('home', where() == 'home'); time.sleep(20); check('not at once: the board may go to 5 GHz', NOTE not in screen()); check('then the home screen says it', seen(35)); shot('radio-home')
        check('for some seconds', wait(lambda: NOTE not in screen(), 16)); q = said(); time.sleep(14); check('once, and nobody asks any more', NOTE not in screen() and said() == q)
    elif part == 'quiet':                               # with a cable the network does not depend on it, and on 5 GHz all is well
        text('192.0.2.7  or  192.0.2.44'); pad('B', 'B'); check('a cable is there too: nothing', not seen(48)); ctl('input', 'pad', 1, 'off'); time.sleep(0.5); text('192.0.2.44'); freq(5180); q = len(said()); pad('B'); check('on 5 GHz: nothing', not seen(48) and 'STATUS' in said()[q:] and air.poll() is None, said()[q:])
    else:
        check('another board: not on the Wi-Fi screen', not seen(14)); pad('B', 'B'); time.sleep(1); q = said(); check('nor on the home screen, and nobody asks', not seen(46) and said() == q)
finally: air.kill(); finish()
sys.exit(bool(failed))
