#!/usr/bin/env python3
"""What lx-core gives every app in its environment.  app_env.py <folder of lx-core>
The data partition is mounted after lx-core has started: the folder for compiled shaders has to work also then."""
import os, re, subprocess, sys, tempfile, time
b = os.path.abspath(sys.argv[1]); here = os.path.dirname(os.path.abspath(__file__)); tmp = tempfile.mkdtemp(); bad = 0
for f in os.listdir(here + '/../boards'):                            # lx-core reads no more of the setting than this
    m = re.search(r'^env = "(.*?)"', open(here + '/../boards/' + f, encoding='utf-8').read(), re.M)
    if m and len(m[1]) > 159: print(f'FAIL {f}: [gpu] env is too long'); bad += 1
open(tmp + '/run', 'w').write('#!/bin/sh\nenv\n'); os.chmod(tmp + '/run', 0o755)          # in place of lx-run
open(tmp + '/board.toml', 'w').write('name = "Test"\nid = "test"\n[gpu]\nenv = "FIRST=1 LONG=' + 'x' * 130 + ' SECOND=-two"\n')
def check(name, ok, out):
    global bad
    print(('PASS ' if ok else 'FAIL ') + name + ('' if ok else '\n' + out), flush=True); bad += not ok
def ctl(*w): return subprocess.run([b + '/lx-ctl', '-s', tmp + '/s', *w], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=30).stdout
core = subprocess.Popen([b + '/lx-core', '--headless', '--no-cgroup', '--run', tmp + '/run', '--socket', tmp + '/s', '--maps', here + '/../core', '--profile', tmp + '/board.toml',
    '--sd', tmp, '--data', tmp + '/data'], stderr=open(tmp + '/log', 'w'))
try:
    for _ in range(200):
        if os.path.exists(tmp + '/s'): break
        time.sleep(0.02)
    o = ctl('run', 'x'); check('the GPU settings of the board reach an app, each as a variable', re.search('^FIRST=1$', o, re.M) and re.search('^SECOND=-two$', o, re.M), o)
    check('without a data partition apps start all the same', 'MESA_SHADER_CACHE_DIR' not in o and 'HOME=/tmp' in o, o)
    os.makedirs(tmp + '/data')                                            # now it is mounted
    o = ctl('run', 'x'); check('compiled shaders are kept, also when the data partition comes after lx-core', f'MESA_SHADER_CACHE_DIR={tmp}/data/shaders\n' in o and os.path.isdir(tmp + '/data/shaders'), o)
    check('and the GPU settings are there at every start', 'SECOND=-two' in o, o)
finally: ctl('quit'); core.wait(10)
sys.exit(bad > 0)
