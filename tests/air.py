"""Stands in for lx-espnow, several of them on one air: air.py <folder of the air> <number, its address> <lost %> <delay ms> [its options].
Everything sent to all reaches the others that are on and on the same channel. 02:00:00:00:00:<number>"""
import heapq, os, random, select, socket, struct, sys, time
H = struct.Struct('<6B6sbBHI'); INFO, START, STOP, ONLY, SEND, RX, SENT = range(1, 8); ALL = b'\xff' * 6
air, no, lost, delay = sys.argv[1], int(sys.argv[2]), float(sys.argv[3]), float(sys.argv[4]) / 1000; me = bytes([2, 0, 0, 0, 0, no]); mine = f'{air}/{no}'
s = socket.socket(fileno=0); r = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM); r.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)
if os.path.exists(mine): os.unlink(mine)
r.bind(mine); chan, on, late, n, rnd = 1, 0, [], 0, random.Random(no)
def tell(t, ok=0, all=0, mac=me, rssi=0, id=0, d=b''): s.send(H.pack(t, ok, chan, 0, on, all, mac, rssi, 0, len(d), id) + d)
try:
    while True:
        now = time.monotonic()
        while late and late[0][0] <= now:
            _, _, c, mac, d = heapq.heappop(late)
            if on and c == chan: tell(RX, all=1, mac=mac, rssi=-50, d=d)
        for q in select.select([s, r], [], [], max(0, late[0][0] - now) if late else None)[0]:
            if q is r:                                  # channel, address, data
                p = r.recv(4096)
                if rnd.random() * 100 >= lost: n += 1; heapq.heappush(late, (time.monotonic() + delay * rnd.uniform(0.3, 1.7), n, p[0], p[1:7], p[7:]))
                continue
            m = s.recv(4096)
            if not m: raise SystemExit
            t, ok, c, _, _, _, mac, _, _, l, id = H.unpack(m[:H.size]); d = m[H.size:]
            if t == START: on = 1; chan = c or chan
            elif t == STOP: on = 0
            if t != SEND: tell(INFO, 1); continue
            for o in os.listdir(air) if mac == ALL else []:
                if o == str(no): continue
                try: r.sendto(bytes([chan]) + me + d, socket.MSG_DONTWAIT, f'{air}/{o}')
                except OSError: pass
            tell(SENT, 0, mac=mac, id=id)
finally: os.unlink(mine)
