"""Settings, System update: with a program in place of lx-update. python3 tests/ui_sysup.py --bin build/pc --apps build/apps-pc"""
import signal
import uikit
from uikit import *
sys.path.insert(0, here + '/../sdk/tools')
import firmware, store

fake = tmp + '/lx-update'
def says_(*lines, end=''): open(fake + '.new', 'w').write('#!/bin/sh\necho "$1" >> ' + tmp + '/asked\n' + '\n'.join(f"printf '%b\\n' '{l}'" if not l.startswith('!') else l[1:] for l in lines) + '\n' + end); os.chmod(fake + '.new', 0o755); os.replace(fake + '.new', fake)
asked = lambda: open(tmp + '/asked').read().split() if os.path.exists(tmp + '/asked') else []
def settings(): go('Search apps'); go(''); pad('RIGHT', 'A')
says = lambda t, s=6: wait(lambda: t in screen(), s)
def refuses(what, f, *w):
    try: f(*w)
    except store.StoreError: check('firmware.py refuses: ' + what, True); return
    check('firmware.py refuses: ' + what, False)
try:
    # -- the tool --
    im = tmp + '/im'; os.mkdir(im); open(im + '/system.txt', 'w').write('serial 1798300000\nversion 2026.12.27-0900\n'); open(im + '/rootfs.squashfs', 'wb').write(os.urandom(5000)); open(im + '/kernel.vfat', 'wb').write(os.urandom(3000))
    k = store.key_new(tmp + '/k.pem', 'x'); other = store.key_new(tmp + '/o.pem', 'x'); firmware.make(tmp + '/up', im, 'rock2f', 'What is\nnew'); firmware.sign(tmp + '/up', tmp + '/k.pem', 'x'); w, files = firmware.look(tmp + '/up', k)
    check('firmware.py makes and signs an update, and finds it right', w['system'] == 'rock2f' and w['text'] == 'What is new' and len(files) == 2, w)
    refuses('a wrong signature', firmware.look, tmp + '/up', other); refuses('a wrong password', firmware.sign, tmp + '/up', tmp + '/k.pem', 'y'); refuses('no text', firmware.make, tmp + '/no', im, 'rock2f', ' '); refuses('a folder in use', firmware.make, tmp + '/up', im, 'rock2f', 'x')
    calls = []
    def gh(c, **_): calls.append(c); return subprocess.CompletedProcess(c, 0, '{"assets": []}', '')
    firmware.publish(tmp + '/up', False, gh); check('publish without --yes only looks', [c[2] for c in calls] == ['view'], calls); firmware.publish(tmp + '/up', True, gh); check('the description goes last', calls[-2][-1].endswith('system.lxu') and len(calls) == 5 and 'GPL-2.0' in calls[-1][-1], calls)
    open(tmp + '/up/' + files[0], 'ab').write(b'x'); refuses('a changed file', firmware.look, tmp + '/up')
    # -- the screen --
    P = subprocess.Popen; subprocess.Popen = lambda c, **o: P(c + ['--update', fake] if isinstance(c, list) and c[-1].endswith('/lx-bt') else c, **o); start(); subprocess.Popen = P
    says_('V 1.0\\t', '!sleep 0.5', 'N'); settings(); check('Settings has it', where() == 'settings' and 'System update' in screen()); go('System update'); pad('A')
    check('it says that it looks', says('Looking for a newer')); check('and that there is none', says('It is the newest') and 'This system: 1.0' in screen()); pad('B')
    says_('V 1.0\\t', 'O 1.1\\tFaster games.'); pad('A'); check('a new one is offered, with what is new', says('New: 1.1') and 'Install' in screen()); shot('sys-offer')
    says_('V 1.0\\t', 'P 0', '!sleep 0.4', 'P 40', '!sleep 1.5', 'P 100', 'D'); pad('A'); check('it shows how far it is', says('Installing 1.1: 40%')); shot('sys-work'); check('and may go on in the background', ring() == 'Go on in the background'); pad('A'); check('Settings again', where() == 'settings')
    check('when it is ready it asks for the restart', says('is installed') and ring() == 'Restart now'); shot('sys-ready'); check('it was asked to look twice and install once', asked() == ['check', 'check', 'install'], asked())
    pad('B'); go('System update'); pad('A'); check('that stays so', says('is installed') and len(asked()) == 3); stop()
    says_('V 1.0\\tThe last update did not start, so the old system is running again.', 'O 1.1\\tx'); P = subprocess.Popen; subprocess.Popen = lambda c, **o: P(c + ['--update', fake] if isinstance(c, list) and c[-1].endswith('/lx-bt') else c, **o); start(); subprocess.Popen = P
    settings(); go('System update'); pad('A'); check('it tells of an update that did not start', says('did not start'))
    says_('V 1.0\\t', 'P 5', '!sleep 60 & echo $! > ' + tmp + '/pid; wait'); pad('A'); says(': 5%'); go('Stop', 'DOWN'); pad('A'); check('Stop ends it', says('Stopped')); check('with everything it started', wait(lambda: not os.path.exists('/proc/' + open(tmp + '/pid').read().strip())))
    says_('V 1.0\\t', 'F The update server cannot be reached.'); go('Try again', 'DOWN'); pad('A'); check('why it failed', says('cannot be reached')); says_('V 1.0\\t'); go('Try again', 'DOWN'); pad('A'); check('a helper that says nothing', says('has stopped')); check('the launcher lost nothing', ctl('status').startswith('app'))
finally: finish()
sys.exit(bool(failed))
