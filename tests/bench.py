"""The board benchmark: it runs, its result file is complete, and its pages show it. python3 tests/bench.py --bin build/pc --apps FOLDER   (with boardbench.papp)"""
import json
import uikit
from uikit import *
uikit.wrap[:] = ['unshare', '-rm', 'sh', here + '/with-sd.sh', sd]
def run(*w, t=100): return subprocess.run([a.bin + '/lx-ctl', '-s', tmp + '/s', 'run', a.apps + '/boardbench.papp', *map(str, w)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding='utf-8', errors='replace', timeout=t).stdout
b = open(a.apps + '/boardbench.papp', 'rb').read(); check('the licences go along: CoreMark and the letters', all(t in b for t in (b'ACCEPTABLE USE AGREEMENT', b'TERMS AND CONDITIONS FOR USE, REPRODUCTION, AND DISTRIBUTION', b'SIL OPEN FONT LICENSE')))
start()
try:
    f = sd + '/data/boardbench/brief.json'; o = run('auto', 'brief', 'cpu', 'mem', 'gpu', 'card', 'heat', 'secs', 4); print(o if a.keep else '', end='')
    check('the benchmark runs to its end', 'END exit 0' in o, o); check('nothing was wrong on the way', not re.search(r'GL error|does not link|shader:|not valid|failed|wrong', o), o)
    j = json.load(open(f)); r = j['results']; two = any(c['kind'] == 'small' for c in j['cores']); kinds = ['fast', 'small', 'all'] if two else ['fast', 'all']
    want = [f'cpu.{k}.{n}' for k in kinds for n in ['mhz', 'coremark', 'interp', 'jumps', 'nbody', 'simd'] if (k, n) != ('all', 'mhz')] + [f'mem.{k}.{n}' for k in kinds for n in ['read', 'write', 'copy']] + [f'cache.{k}.{n}.{8 << i}' for k in kinds if k != 'all' for n in ['read', 'ns'] for i in range(14)]
    want += ['gpu.' + n for n in ['fill', 'texture', 'shader', 'triangles', 'calls', 'upload', 'scene.480', 'scene.720', 'scene.1080']] + ['card.write', 'card.read', 'card.random', 'heat.cpu', 'heat.gpu']
    check('every number is there and above 0', not [k for k in want if not r.get(k, 0) > 0], [k for k in want if not r.get(k, 0) > 0])
    check('main memory answers later than the first cache', r['cache.fast.ns.65536'] > 3 * r['cache.fast.ns.8'], r); check('its file on the card is gone', os.listdir(sd + '/data/boardbench') == ['brief.json'])
    os.rename(f, sd + '/data/boardbench/rock2f.json')
    for i in range(5):
        p = subprocess.Popen([a.bin + '/lx-ctl', '-s', tmp + '/s', 'run', a.apps + '/boardbench.papp', 'page', str(i)], stdout=subprocess.DEVNULL); time.sleep(1.2); w, h, at = shot(f'bench{i}'); ctl('stop', 2000); p.wait(10)
        check(f'page {i + 1} of the result is drawn', len({at(x, y) for x in range(0, w, 7) for y in range(0, h, 7)}) > 3)
    p = subprocess.Popen([a.bin + '/lx-ctl', '-s', tmp + '/s', 'run', a.apps + '/boardbench.papp'], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding='utf-8'); time.sleep(1.2); seen = []
    def look(): w, h, at = shot('menu'); return hash(tuple(at(x, y) for x in range(0, w, 5) for y in range(0, h, 5)))
    for b in ['', 'DOWN', 'DOWN', 'A', 'RIGHT', 'LEFT', 'B']:
        if b: ctl('input', 'pad', 1, hex(1 << BTN[b])); time.sleep(0.15); ctl('input', 'pad', 1, '0'); time.sleep(0.25)
        seen.append(look())
    check('its menu with a pad: down to the last result, its pages and back', len(set(seen[:5])) == 5 and seen[5] == seen[3] and seen[6] == seen[2], seen)
    ctl('input', 'pad', 1, hex(1 << BTN['B'])); time.sleep(0.15); ctl('input', 'pad', 1, '0'); o = p.communicate(timeout=10)[0]; check('and B ends it', 'END exit 0' in o, o)
finally: finish()
sys.exit(bool(failed))
