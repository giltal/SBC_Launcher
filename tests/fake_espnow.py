"""Stands in for lx-espnow: an ESP-NOW radio with made-up boards around it. Started by lx-core. fake_espnow.py <log> [its options]
02:..:0a answers what it gets, 02:..:0b is switched off, what is sent to 02:..:0c is reported only after the next question.
Sent to all: 'flood' brings 100 packets, 'gone' ends the program."""
import socket, struct, sys
H = struct.Struct('<6B6sbBHI'); INFO, START, STOP, ONLY, SEND, RX, SENT = range(1, 8)
s = socket.socket(fileno=0); log = open(sys.argv[1], 'a', buffering=1); log.write('start ' + ' '.join(sys.argv[2:]) + '\n')
ME = bytes([2, 0, 0, 0, 0, 1]); A, B, C = (bytes([2, 0, 0, 0, 0, i]) for i in (10, 11, 12)); ALL = b'\xff' * 6; chan = 6; on = only = 0; held = []
MAX = int(sys.argv[-1]) if sys.argv[-2] == '--max' else 0       # what the board's profile says comes earlier in the line
def tell(t, ok=0, all=0, mac=ME, rssi=0, id=0, d=b''): s.send(H.pack(t, ok, chan, 0, on, all, mac, rssi, only, len(d), id) + d)
while True:
    m = s.recv(4096)
    if not m: break
    t, ok, c, _, _, _, mac, _, _, n, id = H.unpack(m[:H.size]); d = m[H.size:]; assert len(d) == n
    if t != SEND: log.write({INFO: 'info', START: f'start {c}', STOP: 'stop', ONLY: f'only {ok}'}[t] + '\n')
    if t == START: on = 1; chan = c or chan
    elif t == STOP: on = 0
    elif t == ONLY: only = ok
    if t != SEND:
        for h in held: tell(SENT, 0, mac=C, id=h)
        held = []; tell(INFO, 1, id=MAX)
    elif mac == A: tell(SENT, 0, mac=A, id=id); tell(RX, mac=A, rssi=-40, d=(b'R' if d[:1] == b'P' else d[:1]) + d[1:])
    elif mac == B: tell(SENT, 1, mac=B, id=id)
    elif mac == C: held.append(id)
    elif mac == ALL:
        tell(SENT, 0, mac=ALL, id=id)
        if d == b'gone': break
        for i in range(100 if d == b'flood' else 0): tell(RX, all=1, mac=A, rssi=-50, d=bytes([i]) * 1470)
        if d[:1] == b'H': tell(RX, all=1, mac=A, rssi=-50, d=b'R' + d[1:])
log.write('end\n')
