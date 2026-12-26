#!/usr/bin/env python3
"""papp_build.py and papp_check.py on small apps, good and bad. check_test.py <work folder>"""
import os, subprocess, sys
R = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); T = sys.argv[1]; os.makedirs(T, exist_ok=True)
sys.path.insert(0, R + '/sdk/tools')
import papp_check
env = {k: v for k, v in os.environ.items() if not k.startswith('PAPP_')}; env['PAPP_OUT'] = T
ZIG = [sys.executable, '-m', 'ziglang', 'cc']; bad = []
HEAD = '#include <papp/papp.h>\nPAPP_MANIFEST(.id = "test.app", .name = "Test");\n'
def ok(name, cond, detail=''):
    print(('ok   ' if cond else 'FAIL ') + name, '' if cond else detail)
    if not cond: bad.append(name)
def build(name, src, ext='.c', **e):
    f = f'{T}/{name}{ext}'; open(f, 'w').write(src)
    p = subprocess.run([sys.executable, R + '/sdk/tools/papp_build.py', '--name', name, '--src', f], env={**env, **e}, capture_output=True, text=True)
    return p.returncode, p.stdout + p.stderr, f'{T}/{name}/{name}.papp'
def why(path, arch='arm64'):
    try: return '; '.join(papp_check.check(open(path, 'rb').read(), arch)[1])
    except papp_check.CheckError as e: return str(e)

# the C library extras do what the BSD ones do; built for this computer, and called from Python
r, o, f = build('extra', HEAD + '#include <string.h>\n#include <stdlib.h>\n#define X __attribute__((visibility("default")))\n'
    'X size_t cpy(char *d, const char *s, size_t n) { return strlcpy(d, s, n); }\nX size_t cat(char *d, const char *s, size_t n) { return strlcat(d, s, n); }\n'
    'X char *num(int v, char *s, int b) { return itoa(v, s, b); }\nint main(void) { return 0; }', PAPP_CC='gcc')
ok('builds with gcc for this computer', r == 0, o)
lib = f'{T}/libextra.so'
import ctypes
src = open(R + '/sdk/runtime/libc_extra.c').read().replace('visibility("hidden")', 'visibility("default")'); open(T + '/x.c', 'w').write(src)
subprocess.run(['gcc', '-w', '-shared', '-fPIC', T + '/x.c', '-o', lib], check=True); L = ctypes.CDLL(os.path.abspath(lib)); L.itoa.restype = ctypes.c_char_p
b = ctypes.create_string_buffer(b'\x55' * 8, 8)
ok('strlcpy cuts and ends the text', L.strlcpy(b, b'abcdef', 4) == 6 and b.raw[:5] == b'abc\0\x55', b.raw)
ok('strlcat too', L.strlcat(b, b'xyz', 5) == 6 and b.raw[:6] == b'abcx\0\x55', b.raw)
ok('strlcat with a full buffer', L.strlcat(b, b'xyz', 2) == 5 and b.raw[:5] == b'abcx\0', b.raw)
big = ctypes.create_string_buffer(40)
ok('itoa', L.itoa(-2147483648, big, 10) == b'-2147483648' and L.itoa(255, big, 16) == b'ff' and L.itoa(0, big, 10) == b'0')

r, o, good = build('good', HEAD + '#include <math.h>\n#include <string.h>\nint main(int c, char **v) { char b[9]; strlcpy(b, v[0], 9); papp_log("%s %f\\n", b, sin(c)); return 0; }')
ok('a good app passes', r == 0 and 'ok: Test (test.app)' in o, o)
r, o, f = build('good_cpp', HEAD + '#include <string>\n#include <vector>\nint main(int c, char **v) { std::vector<std::string> x(c, "a"); papp_log("%d\\n", (int)x.size()); return 0; }', '.cpp')
ok('C++ with its library inside', r == 0, o)
r, o, f = build('paths', HEAD + 'int main(void) { papp_log("%s\\n", __FILE__); return 0; }'); b = open(f, 'rb').read()
ok('no folder of the PC it was built on in an app', r == 0 and b'paths.c' in b and os.path.abspath(T).encode() not in b and os.path.expanduser('~').encode() not in b, o)
ok('an app for another processor', 'built for arm64' in why(good, 'x86_64'))
r, o, f = build('good_gl', HEAD + '#include <papp/gpu.h>\n#include <GLES2/gl2.h>\nint main(void) { glClearColor(0, 1, 0, 1); glClear(GL_COLOR_BUFFER_BIT); return papp_gpu() == 0; }')
ok('OpenGL ES 2.0, and only what is called', r == 0 and b'glClearColor' in open(f, 'rb').read() and b'glDrawArrays' not in open(f, 'rb').read(), o)
r, o, f = build('good_gl21', '#define GL_GLEXT_PROTOTYPES\n' + HEAD + '#include <papp/gpu.h>\n#include <GL/gl.h>\nint main(int, char **) { glBegin(GL_POLYGON); glMultiTexCoord2f(GL_TEXTURE1, 0, 1); glEnd(); return glCreateProgram(); }', '.cpp')
ok('OpenGL 2.1, from C++', r == 0, o)
r, o, f = build('missing', HEAD + 'int esp_timer_get(void); int main(void) { return esp_timer_get(); }')
ok('a function that nobody has fails the build', r != 0 and 'esp_timer_get' in o and not os.path.exists(f), o)
r, o, f = build('nomanifest', '#include <papp/papp.h>\nint main(void) { return 0; }')
ok('no manifest', r != 0 and not os.path.exists(f), o)

os.makedirs(T + '/p4/apps/icon', exist_ok=True); open(T + '/p4/apps/icon/main.c', 'w').write(HEAD + 'int main(void) { return 0; }')
open(T + '/p4/apps/icon/build.py', 'w').write('import os, papp_build\nh = os.path.dirname(os.path.abspath(__file__)); o = h + "/../../build/apps/icon"\n'
    'papp_build.build("icon", [h + "/main.c"], libc=True, out_dir=o, extra_cflags=["-march=rv32imafc", "-Umain"])\nopen(o + "/icon.png", "w").write("x")\n')
p = subprocess.run([sys.executable, R + '/sdk/tools/papp_build.py', T + '/p4/apps/icon/build.py'], env=env, capture_output=True, text=True)
ok('a P4 build script: its results come to our folder, nothing stays in its own', p.returncode == 0 and {'icon.png', 'icon.papp', 'icon.elf'} <= set(os.listdir(T + '/icon')) and os.listdir(T + '/p4') == ['apps'], p.stdout + p.stderr)

def raw(name, src, target='aarch64-linux-gnu.2.36', *flags):
    f = f'{T}/{name}.c'; open(f, 'w').write(src); out = f'{T}/{name}.papp'
    subprocess.run(ZIG + ['-target', target, '-w', '-fPIC', '-shared', f'-I{R}/abi', f, '-Wl,--allow-shlib-undefined', *flags, '-o', out], check=True); return out
REC = '#include "papp_abi_sbc.h"\nstatic papp_import_t im[] = { { %s, 0 } };\nstatic const papp_manifest_t mf = { PAPP_MANIFEST_MAGIC, 0, "a", "b", "1.0.0" };\n' \
      'static int m(int c, char **v) { return %s; }\n__attribute__((visibility("default"))) papp_module_t papp_module = { PAPP_MODULE_MAGIC, PAPP_MODULE_FMT, 1, im, &mf, m };\n'
SYS = "PAPP_FOURCC('S','Y','S',' '), 1, PAPP_IMPORT_REQUIRED"
ok('the same record made by hand passes', why(raw('hand', REC % (SYS, '0'))) == '', why(T + '/hand.papp'))
ok('an interface that does not exist', 'NOPE v3' in why(raw('nope', REC % ("PAPP_FOURCC('N','O','P','E'), 3, PAPP_IMPORT_REQUIRED", '0'))))
ok('but an optional one may be missing', why(raw('opt', REC % ("PAPP_FOURCC('N','O','P','E'), 3, PAPP_IMPORT_OPTIONAL", '0'))) == '')
ok('a newer C library than the board has', 'GLIBC_2.38' in why(raw('newlibc', 'unsigned long strlcpy(char *, const char *, unsigned long); char g[4];\n' + REC % (SYS, 'strlcpy(g, v[0], 4)'), 'aarch64-linux-gnu.2.38')), why(T + '/newlibc.papp'))
ok('not an app at all', 'papp_module' in why(raw('plain', 'int nothing;')))
ok('text', 'not a program' in why(R + '/README.md') if os.path.exists(R + '/README.md') else True)
ok('a P4 app', 'a P4 app' in (open(T + '/p4.papp', 'wb').write(b'PAP2' + bytes(100)) and why(T + '/p4.papp')))
d = open(good, 'rb').read(); crashes = 0
import io
for n in list(range(0, 400, 7)) + list(range(400, len(d), max(1, len(d) // 60))):       # cut short, and with damaged bytes
    for x in (d[:n], d[:n] + bytes([d[n] ^ 0xFF]) + d[n + 1:]):
        open(T + '/cut.papp', 'wb').write(x)
        try: papp_check.report(T + '/cut.papp', out=io.StringIO())
        except Exception as e: crashes += 1; print('  ', n, repr(e))
ok('damaged files never crash the checker', crashes == 0)
print(len(bad), 'failed'); sys.exit(bool(bad))
