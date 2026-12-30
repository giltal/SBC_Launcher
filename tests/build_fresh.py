#!/usr/bin/env python3
"""os/fresh.py finds and replaces the old copies of a rebuilt package. Twice a new GPU driver was built and the image had the old one."""
import os, subprocess, sys, tempfile
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
with tempfile.TemporaryDirectory() as o:
    def put(p, text, when, *also):
        for d in (p, *also): os.makedirs(os.path.dirname(f'{o}/{d}'), exist_ok=True)
        open(f'{o}/{p}', 'w').write(text); os.utime(f'{o}/{p}', (when, when))
        for d in also: os.link(f'{o}/{p}', f'{o}/{d}')
    def f(p, n='usr/lib/a.so'): return f'per-package/{p}/target/{n}'
    def run(*a): r = subprocess.run([sys.executable, R + '/os/fresh.py', o, *a], capture_output=True, text=True); return r.returncode, r.stdout
    def read(p): return open(f'{o}/{p}').read()
    bad = 0
    def check(n, ok, why=''):
        global bad; print('PASS' if ok else 'FAIL', n, '' if ok else why); bad += not ok
    put(f('mesa'), 'old', 100, f('egl'), f('app')); put('build/mesa-1/.files-list.txt', 'mesa,./usr/lib/a.so\n', 100)
    r = run(); check('fresh: nothing to say about a first build', r == (0, ''), r)
    os.unlink(o + '/' + f('mesa')); put(f('mesa'), 'newer', 200)
    r = run(); check('fresh: old copies are found, and left alone', r[0] == 1 and 'a.so in app, egl' in r[1] and read(f('app')) == 'old', r)
    put('build/mesa-1/.files-list.txt', '', 200)
    r = run('fix'); check('fresh: also when Buildroot does not know whose it is: replaced', r[0] == 1 and read(f('app')) == read(f('egl')) == read(f('mesa')) == 'newer' and run() == (0, ''), r)
    put(f('x', 'bin/s'), 'x', 100); put(f('y', 'bin/s'), 'yy', 200); put('build/x-1/.files-list.txt', 'x,./bin/s\n', 1); put('build/y-1/.files-list.txt', 'y,./bin/s\n', 1)
    r = run('fix'); check('fresh: what two packages bring stays as it is', r[0] == 0 and read(f('x', 'bin/s')) == 'x', r)
sys.exit(bad > 0)
