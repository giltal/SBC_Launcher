"""ESP-NOW for apps, with a stand-in for the radio's program. python3 tests/espnow.py --bin build/pc --apps build/apps-pc"""
import uikit
from uikit import *
prog = tmp + '/espnow'; log = tmp + '/en.log'; open(log, 'w'); said = lambda: open(log).read(); uikit.extra += ['--espnow', prog]
def run(app, *w, stop=0):
    p = subprocess.Popen([a.bin + '/lx-ctl', '-s', tmp + '/s', 'run', a.apps + '/' + app + '.papp', *map(str, w)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding='utf-8', errors='replace')
    if stop: time.sleep(stop); ctl('stop', 2000)
    o = p.communicate(timeout=60)[0]; m = re.search(r'END exit (-?\d+)', o); return o, int(m.group(1)) if m else None
start()
try:
    o, r = run('espn_test', 'none'); check('no ESP-NOW here: it says so', r == 0, o)
    open(prog, 'w').write(f'#!/bin/sh\nexec python3 {here}/fake_espnow.py {log} "$@"\n'); os.chmod(prog, 0o755)
    o, r = run('hello'); check('an app that does not ask gets no radio', said() == '', said())
    o, r = run('espn_test'); check('the rules of ESP-NOW', r == 0, o + said()); check("it knows the driver's setting and Wi-Fi's folder", re.match(r'start --wpa \S+ --max 0 --knob /sys/\S+/espnow\n', said()), said())
    check('the radio ends with the app', wait(lambda: said().endswith('end\n')), said()); open(log, 'w')
    o, r = run('espn_test', 'wait', stop=1); check('an app that waits for a packet can be ended', r == 7, o); check('and the radio with it', wait(lambda: said().endswith('end\n')), said())
    o, r = run('espn_test', 'gone'); check('the radio ends, the app goes on', r == 0, o)
    o, r = run('espnow_test', 'ping', 100, 1470, 6); check("the P4's own test app", r == 0 and re.search(r'\b0 lost|lost 0\b', o), o); print(''.join(l + '\n' for l in o.splitlines() if 'lost' in l or 'round' in l), end='')
    small = open(prog).read().replace('"$@"', '"$@" --max 1420'); open(prog, 'w').write(small)
    o, r = run('espn_test', 'small'); check('a Wi-Fi chip that sends less than 1470 bytes: the app is told, and larger ones are refused', r == 0, o)
    check('no helper is left over', not subprocess.run(['pgrep', '-f', log], stdout=subprocess.PIPE).stdout)
finally: ctl('quit'); uikit.core.wait(10)
sys.exit(bool(failed))
