"""NET for apps, against a server on this computer. python3 tests/net.py --bin build/pc --apps build/apps-pc"""
import datetime, ipaddress, socket, socketserver, ssl, threading
import uikit
from uikit import *
from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
k = ec.generate_private_key(ec.SECP256R1()); n = x509.Name([x509.NameAttribute(x509.oid.NameOID.COMMON_NAME, 'test')]); now = datetime.datetime.utcnow(); d = datetime.timedelta(days=2)
c = (x509.CertificateBuilder().subject_name(n).issuer_name(n).public_key(k.public_key()).serial_number(1).not_valid_before(now - d).not_valid_after(now + d)
     .add_extension(x509.SubjectAlternativeName([x509.DNSName('localhost'), x509.IPAddress(ipaddress.ip_address('127.0.0.1'))]), False).add_extension(x509.BasicConstraints(True, None), True).sign(k, hashes.SHA256()))
pem = tmp + '/ca.pem'; key = tmp + '/key.pem'; open(pem, 'wb').write(c.public_bytes(serialization.Encoding.PEM)); os.chmod(pem, 0o644)
open(key, 'wb').write(k.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.TraditionalOpenSSL, serialization.NoEncryption()))
BIG = b'a' * 49999 + b'z'; ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); ctx.load_cert_chain(pem, key)
class H(socketserver.BaseRequestHandler):
    def handle(self):
        s = self.request
        try:
            s.settimeout(20)
            if self.server.tls: s = ctx.wrap_socket(s, server_side=True)
            self.talk(s)
            if self.server.tls: s.unwrap()
        except (OSError, ssl.SSLError, ValueError): pass
        finally: s.close()
    def talk(self, s):
        q = b''
        while not q.endswith(b'\n'):
            x = s.recv(1)
            if not x: return
            q += x
            if q == b'\x16': return s.sendall(b'no TLS here\n')       # its greeting
        if q == b'echo\n':
            while True:
                x = s.recv(65536)
                if not x: return
                s.sendall(x)
        if q == b'ten\n':
            s.sendall(b'0123456789')
            return self.talk(s)
        if q == b'bye\n': return
        while b'\r\n\r\n' not in q: q += s.recv(4096)
        head, body = q.split(b'\r\n\r\n', 1); w = head.split(b' '); m, p = w[0].decode(), w[1].decode(); f = dict(l.split(': ', 1) for l in head.decode().split('\r\n')[1:])
        while len(body) < int(f.get('Content-Length', 0)): body += s.recv(4096)
        ok = b'HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n'; to = lambda c, l: s.sendall(f'HTTP/1.1 {c} Go\r\nLocation: {l}\r\nContent-Length: 0\r\n\r\n'.encode()); me = f'http{"s" * self.server.tls}://127.0.0.1:{self.server.server_address[1]}'
        if p == '/len': s.sendall(ok + b'Content-Length: 50000\r\n\r\n' + (BIG if m != 'HEAD' else b''))
        elif p == '/chunked': s.sendall(ok + b'Transfer-Encoding: chunked\r\n\r\n' + b''.join(b'%x;x=1\r\n%s\r\n' % (len(BIG[i:i + 777]), BIG[i:i + 777]) for i in range(0, 50000, 777)) + b'0\r\nTrailer: x\r\n\r\n')
        elif p == '/close': s.sendall(ok + b'\r\n' + BIG)
        elif p == '/go': to(302, '/go2')
        elif p == '/go2': to(301, me + '/len')
        elif p == '/loop': to(302, '/loop')
        elif p == '/post': r = f'{m} {f.get("X-Test")} '.encode() + body; s.sendall(ok + b'Content-Length: %d\r\n\r\n' % len(r) + r)
        elif p == '/post303': to(303, '/len')
        elif p == '/short': s.sendall(ok + b'Content-Length: 50000\r\n\r\n' + BIG[:30000])
        elif p == '/shortchunk': s.sendall(ok + b'Transfer-Encoding: chunked\r\n\r\n400\r\n' + BIG[:100])
        elif p == '/garbage': s.sendall(b'what do you want?\r\n\r\n')
        elif p == '/huge': s.sendall(ok + b'X: y\r\n' * 5000)
        elif p == '/slow': time.sleep(6)
        else: s.sendall(b'HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n')
class T(socketserver.ThreadingTCPServer): allow_reuse_address = daemon_threads = True; request_queue_size = 300; handle_error = lambda *x: None
def serve(tls): s = T(('0.0.0.0', 0), H); s.tls = tls; threading.Thread(target=s.serve_forever, daemon=True).start(); return s.server_address[1]
port, tport = serve(False), serve(True)
u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); u.bind(('127.0.0.1', port))
def udp():
    while True: x, f = u.recvfrom(2000); u.sendto(x.upper(), f)
threading.Thread(target=udp, daemon=True).start()
def run(app, *w, stop=0):
    p = subprocess.Popen([a.bin + '/lx-ctl', '-s', tmp + '/s', 'run', a.apps + '/' + app + '.papp', *map(str, w)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding='utf-8', errors='replace')
    if stop: time.sleep(stop); t = time.time(); ctl('stop', 5000)
    o = p.communicate(timeout=90)[0]
    if stop: p.took = time.time() - t
    m = re.search(r'END exit (-?\d+)', o); return o, int(m.group(1)) if m else None, getattr(p, 'took', 0)
os.chmod(tmp, 0o755); start()
if a.part == 'none':                                   # in a network namespace of its own, with nothing in it
    o, r, _ = run('net_test', 'info', 600); check('no network: the app is told so', 'up -5 state 1' in o and 'event' not in o, o); ctl('quit'); uikit.core.wait(10); sys.exit(bool(failed))
try:
    o, r, _ = run('net_test', port, tport, pem); print(''.join('  ' + l + '\n' for l in o.splitlines() if re.search(r'\bok  |FAIL', l)), end=''); check('sockets, TLS and HTTP for apps', r == 0 and '0 failed' in o, o)
    o, r, t = run('net_test', 'wait', port, stop=1.5); check(f'an app that waits for the network ends at once ({t * 1000:.0f} ms)', r == 7 and t < 1, o)
    o, r, _ = run('net_test', 'info'); check('it can say which network this is', r == 0 and ('up 0 state 3' in o and 'event 1' in o or 'up -5' in o), o)
finally: ctl('quit'); uikit.core.wait(10)
sys.exit(bool(failed))
