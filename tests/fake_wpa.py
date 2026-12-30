"""Stands in for wpa_supplicant: its control socket with a few made-up networks. python3 fake_wpa.py <folder> <log of commands>"""
import os, socket, sys, threading
d, log = sys.argv[1:]; os.makedirs(d, exist_ok=True); p = d + '/wlan0'; os.path.exists(p) and os.unlink(p)
s = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM); s.bind(p)
AIR = [('Neighbour', '[WPA2-PSK-CCMP][ESS]', -80), ('Home net', '[WPA2-PSK-CCMP][ESS]', -50), ('Home net', '[WPA2-PSK-CCMP][ESS]', -70), ('Caf\\xc3\\xa9', '[ESS]', -60), ('Office', '[WPA2-EAP-CCMP][ESS]', -62), ('Newest', '[WPA2-SAE-CCMP][ESS]', -63), ('', '[WPA2-PSK-CCMP][ESS]', -40)]
AIR += [(f'Far {i}', '[WPA2-PSK-CCMP][ESS]', -81 - i) for i in range(8)]
nets = {}; cur = None; who = None; nxt = 0
def send(ev):
    try: who and s.sendto(b'<3>' + ev.encode(), who)
    except OSError: pass                              # nobody listens any more
def tell(t, ev, wait=0.0): threading.Timer(wait, send, [ev]).start()
def attempt():
    global cur
    n = next((k for k, v in nets.items() if not v.get('off')), None); new = cur != n and cur is not None; cur = None
    if new: tell(0, 'CTRL-EVENT-DISCONNECTED bssid=00:00:00:00:00:00 reason=3')
    if n is None: return
    v = nets[n]; name = bytes.fromhex(v.get('ssid', '')).decode()
    if name == 'Home net' and v.get('psk') != '"rightpass"': tell(0, f'CTRL-EVENT-SSID-TEMP-DISABLED id={n} ssid="{name}" auth_failures=1 duration=10 reason=WRONG_KEY', 0.1)
    elif name.startswith('Far'): pass
    else: cur = n; tell(0, f'CTRL-EVENT-CONNECTED - Connection to 02:00:00:00:00:01 completed [id={n} id_str=]', 0.1)
def esc(b): return ''.join(chr(c) if 32 <= c < 127 else f'\\x{c:02x}' for c in b)
while True:
    m, a = s.recvfrom(4096); c = m.decode(); w = c.split(' ', 3); r = 'OK\n'; open(log, 'a').write(c + '\n')
    if w[0] == 'ATTACH': who = a
    elif w[0] == 'GET_CAPABILITY': r = 'NONE WPA-PSK WPA-PSK-SHA256'
    elif w[0] == 'SCAN': tell(0, 'CTRL-EVENT-SCAN-RESULTS ', 0.05)
    elif w[0] == 'SCAN_RESULTS': r = 'bssid / frequency / signal level / flags / ssid\n' + ''.join(f'02:00:00:00:00:{i:02x}\t2412\t{g}\t{f}\t{n}\n' for i, (n, f, g) in enumerate(AIR))
    elif w[0] == 'LIST_NETWORKS': r = 'network id / ssid / bssid / flags\n' + ''.join(f"{k}\t{esc(bytes.fromhex(v['ssid']))}\tany\t{'[DISABLED]' if v.get('off') else '[CURRENT]' if k == cur else ''}\n" for k, v in nets.items())
    elif w[0] == 'STATUS': r = 'bssid=02:00:00:00:00:01\n' + (f"ssid={esc(bytes.fromhex(nets[cur]['ssid']))}\nid={cur}\nfreq={open(d + '/../wpa.freq').read().strip() if os.path.exists(d + '/../wpa.freq') else 2412}\nwpa_state=COMPLETED\nip_address=192.0.2.44\n" if cur is not None else 'wpa_state=SCANNING\n')
    elif w[0] == 'ADD_NETWORK': r = f'{nxt}\n'; nets[nxt] = {'off': 1}; nxt += 1
    elif w[0] == 'SET_NETWORK': nets[int(w[1])][w[2]] = w[3]
    elif w[0] == 'REMOVE_NETWORK':
        if int(w[1]) == cur: cur = None; tell(0, 'CTRL-EVENT-DISCONNECTED bssid=00:00:00:00:00:00 reason=3')
        nets.pop(int(w[1]))
    elif w[0] == 'SELECT_NETWORK':
        for k, v in nets.items(): v['off'] = k != int(w[1])
        attempt()
    elif w[0] in ('ENABLE_NETWORK', 'DISABLE_NETWORK'):
        for v in nets.values(): v['off'] = w[0][0] == 'D'
        if w[0][0] == 'D' or cur is None: attempt()
    elif w[0] not in ('SAVE_CONFIG', 'REASSOCIATE'): r = 'UNKNOWN COMMAND\n'
    try: s.sendto(r.encode(), a)
    except OSError: pass                              # it has gone meanwhile
