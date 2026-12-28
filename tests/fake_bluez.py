#!/usr/bin/python3
"""Stands in for BlueZ on a bus of its own (DBUS_SYSTEM_BUS_ADDRESS), with made-up devices. Needs python3-dbus and python3-gi. /usr/bin/python3 fake_bluez.py <log>"""
import sys, dbus, dbus.service, dbus.mainloop.glib
from gi.repository import GLib
dbus.mainloop.glib.DBusGMainLoop(set_as_default=True); bus = dbus.SystemBus(); OM = 'org.freedesktop.DBus.ObjectManager'; PR = 'org.freedesktop.DBus.Properties'
def log(*w): open(sys.argv[1], 'a').write(' '.join(map(str, w)) + '\n')
class Err(dbus.DBusException):
    def __init__(s, n): super().__init__(n); s._dbus_error_name = 'org.bluez.Error.' + n
class Obj(dbus.service.Object):
    def __init__(s, path, iface, props): s.path, s.iface, s.p = path, iface, props; super().__init__(bus, path)
    def change(s, **k): s.p.update(k); s.PropertiesChanged(s.iface, k, [])
    @dbus.service.signal(PR, 'sa{sv}as')
    def PropertiesChanged(s, i, c, inv): pass
    @dbus.service.method(PR, 'ssv')
    def Set(s, i, k, v): log('set', s.path.split('/')[-1], k, bool(v)); s.change(**{k: v})
class Dev(Obj):
    def __init__(s, n, name, icon, **k):
        a = f'02:00:00:00:01:{n:02X}'; super().__init__('/org/bluez/hci0/dev_' + a.replace(':', '_'), 'org.bluez.Device1', dict(Address=a, Alias=name or a, Paired=False, Connected=False, RSSI=dbus.Int16(-60 - n), UUIDs=dbus.Array(k.pop('uuids', []), 's'), **({'Name': name} if name else {}), **({'Icon': icon} if icon else {}))); s.k = k
    @dbus.service.method('org.bluez.Device1', async_callbacks=('ok', 'bad'))
    def Pair(s, ok, bad):
        log('pair', s.p['Name']); ag = bus.get_object(*agent); I = 'org.bluez.Agent1'
        def done(*x): s.change(Paired=True); ok()
        def no(e): log('agent refused', e.get_dbus_name()); bad(Err('AuthenticationRejected'))
        if s.k.get('refuses'): GLib.timeout_add(100, lambda: bad(Err('AuthenticationFailed')))
        elif s.k.get('slow'): GLib.timeout_add(2000, done)
        elif s.k.get('keys'): ag.DisplayPasskey(s, dbus.UInt32(4711), dbus.UInt16(0), dbus_interface=I, reply_handler=lambda: GLib.timeout_add(700, done), error_handler=no)
        else:       # first another device tries to use the moment
            ag.RequestAuthorization(devs[4], dbus_interface=I, reply_handler=lambda: log('A STRANGER WAS LET IN'), error_handler=lambda e: ag.RequestAuthorization(s, dbus_interface=I, reply_handler=done, error_handler=no))
    @dbus.service.method('org.bluez.Device1')
    def Connect(s):
        log('connect', s.p['Name'])
        if s.k.get('stale') and s.p['Paired']: raise Err('Failed')
        s.change(Connected=True)
    @dbus.service.method('org.bluez.Device1')
    def CancelPairing(s): log('cancel', s.p['Name'])
class Adapter(Obj):
    @dbus.service.method('org.bluez.Adapter1')
    def StartDiscovery(s):
        log('scan 1')
        def come():
            for d in devs:
                if d not in shown: shown.append(d); root.InterfacesAdded(d, {d.iface: d.p})
        GLib.timeout_add(62000 if sys.argv[2:] == ['late'] else 150, come)
    @dbus.service.method('org.bluez.Adapter1')
    def StopDiscovery(s): log('scan 0')
    @dbus.service.method('org.bluez.Adapter1', 'o')
    def RemoveDevice(s, p):
        d = next(x for x in shown if x.path == p); log('remove', d.p['Name']); shown.remove(d); d.p.update(Paired=False, Connected=False); root.InterfacesRemoved(p, [d.iface])
        if d.k.get('stale'): GLib.timeout_add(300, lambda: (shown.append(d), root.InterfacesAdded(d, {d.iface: d.p})) and False)
class Root(dbus.service.Object):
    @dbus.service.method(OM, '', 'a{oa{sa{sv}}}')
    def GetManagedObjects(s): return {o.path: {o.iface: o.p} for o in [ad] + shown}
    @dbus.service.signal(OM, 'oa{sa{sv}}')
    def InterfacesAdded(s, o, i): pass
    @dbus.service.signal(OM, 'oas')
    def InterfacesRemoved(s, o, i): pass
class Agents(dbus.service.Object):
    @dbus.service.method('org.bluez.AgentManager1', 'os', sender_keyword='who')
    def RegisterAgent(s, p, c, who=None): global agent; agent = (who, p); log('agent', c)
agent = None; root = Root(bus, '/'); mgr = Agents(bus, '/org/bluez'); ad = Adapter('/org/bluez/hci0', 'org.bluez.Adapter1', dict(Powered=False))
devs = [Dev(1, 'Old pad', 'input-gaming'), Dev(2, 'Wireless Controller', 'input-gaming'), Dev(3, 'Keys', 'input-keyboard', keys=1), Dev(4, 'A phone', 'phone'), Dev(5, 'Stranger', 'input-gaming', refuses=1),
        Dev(6, None, None), Dev(7, 'Small pad', None, uuids=['00001812-0000-1000-8000-00805f9b34fb'])]
devs[0].p.update(Paired=True); del devs[0].p['RSSI']; shown = devs[:1]
if sys.argv[2:] == ['new']: devs.pop(0); shown = []; devs.insert(0, Dev(8, 'Weak pad', 'input-gaming'))        # a system that knows nobody yet
if sys.argv[2:] == ['late']: devs = [Dev(9, 'Slow pad', 'input-gaming', slow=1)]; shown = []      # somebody who first has to find the button
if sys.argv[2:] == ['old']: devs = [Dev(10, 'Old pad', 'input-gaming', stale=1, slow=1)]; devs[0].p.update(Paired=True); shown = devs[:]      # near, known here, but it was paired elsewhere since
name = dbus.service.BusName('org.bluez', bus); GLib.MainLoop().run()
