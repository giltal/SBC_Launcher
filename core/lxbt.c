/* lx-bt: Bluetooth controllers, keyboards and mice, for lx-core. Runs only while somebody looks at a screen about it, and ends with its input.
 * It talks to BlueZ over D-Bus. Lines in:  scan 0|1, pair <address>, connect <address>, forget <address>
 * Lines out:  A 0|1 (is there an adapter)   D <address> <paired> <connected> <dBm or 0> <kind> <name>   X <address> (gone)   K <what to type on the keyboard>   N <a message, may be empty> */
#include <dbus/dbus.h>
#include <errno.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <signal.h>
#include <unistd.h>

enum { DEVS = 96, PAIR_MS = 45000, CALL_MS = 25000 };
#define BZ "org.bluez"
#define PROPS "org.freedesktop.DBus.Properties"
#define AGENT "/lx/agent"
typedef struct { char path[80], addr[18], name[100], icon[40]; bool paired, on, hid, told, seen; int rssi; } dev_t_;
static dev_t_ s_dev[DEVS]; static int s_n;
static DBusConnection *s_c; static char s_ad[80], s_busy[80]; static bool s_scan, s_scanning, s_retry;         /* the adapter; the device that is being paired or connected */

static void say(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); putchar('\n'); fflush(stdout); }
static void clean(char *o, size_t n, const char *s) { size_t k = 0; for (; *s && k + 1 < n; s++) o[k++] = (uint8_t)*s < 32 ? ' ' : *s; o[k] = 0; }
static dev_t_ *by_path(const char *p) { for (int i = 0; i < s_n; i++) if (!strcmp(s_dev[i].path, p)) return &s_dev[i]; return NULL; }
static dev_t_ *by_addr(const char *a) { for (int i = 0; i < s_n; i++) if (!strcmp(s_dev[i].addr, a)) return &s_dev[i]; return NULL; }
static void show(dev_t_ *d)
{
	bool want = d->hid && *d->name && (d->paired || d->seen);
	if (!want) { if (d->told) say("X %s", d->addr); d->told = false; return; }
	d->told = true;
	say("D %s %d %d %d %s %s", d->addr, d->paired, d->on, d->rssi, strstr(d->icon, "keyboard") ? "keyboard" : strstr(d->icon, "mouse") || strstr(d->icon, "tablet") ? "mouse" : "pad", d->name);
}

/* -- calls -- */
typedef void (*done_t)(DBusMessage *r, char *path);
static void on_done(DBusPendingCall *p, void *u)
{
	void **v = u; DBusMessage *r = dbus_pending_call_steal_reply(p);
	if (v[0]) ((done_t)v[0])(r, v[1]);
	if (r) dbus_message_unref(r);
}
static void free_done(void *u) { void **v = u; free(v[1]); free(v); }
static void call(DBusMessage *m, int ms, done_t f, const char *path)
{
	DBusPendingCall *p = NULL; void **v = calloc(2, sizeof *v); v[0] = (void *)f; v[1] = strdup(path);
	if (!dbus_connection_send_with_reply(s_c, m, &p, ms) || !p) { free_done(v); dbus_message_unref(m); return; }
	dbus_pending_call_set_notify(p, on_done, v, free_done); dbus_pending_call_unref(p); dbus_message_unref(m);
}
static DBusMessage *msg(const char *path, const char *i, const char *m) { return dbus_message_new_method_call(BZ, path, i, m); }
static void simple(const char *path, const char *i, const char *m, int ms, done_t f) { call(msg(path, i, m), ms, f, path); }
static void set_bool(const char *path, const char *i, const char *k, bool on)
{
	DBusMessage *m = msg(path, PROPS, "Set"); DBusMessageIter a, v; dbus_bool_t b = on;
	dbus_message_append_args(m, DBUS_TYPE_STRING, &i, DBUS_TYPE_STRING, &k, DBUS_TYPE_INVALID);
	dbus_message_iter_init_append(m, &a); dbus_message_iter_open_container(&a, DBUS_TYPE_VARIANT, "b", &v); dbus_message_iter_append_basic(&v, DBUS_TYPE_BOOLEAN, &b); dbus_message_iter_close_container(&a, &v);
	call(m, CALL_MS, NULL, path);
}

/* -- looking for devices -- */
static void scan_done(DBusMessage *r, char *p) { (void)p; if (!r || dbus_message_get_type(r) == DBUS_MESSAGE_TYPE_ERROR) { s_scanning = false; s_retry = true; } }
static void scan_now(void)
{
	bool want = s_scan && *s_ad && !*s_busy;               /* pairing goes better while it does not look around */
	if (want == s_scanning || !*s_ad) return;
	s_scanning = want; simple(s_ad, BZ ".Adapter1", want ? "StartDiscovery" : "StopDiscovery", CALL_MS, want ? scan_done : NULL);
}

/* -- what BlueZ knows -- */
static void device_props(dev_t_ *d, DBusMessageIter *dict)
{
	for (; dbus_message_iter_get_arg_type(dict) == DBUS_TYPE_DICT_ENTRY; dbus_message_iter_next(dict)) {
		DBusMessageIter e, v; const char *k, *s; dbus_bool_t b; dbus_int16_t r;
		dbus_message_iter_recurse(dict, &e); dbus_message_iter_get_basic(&e, &k); dbus_message_iter_next(&e); dbus_message_iter_recurse(&e, &v);
		int t = dbus_message_iter_get_arg_type(&v);
		if (t == DBUS_TYPE_STRING) {
			dbus_message_iter_get_basic(&v, &s);
			if (!strcmp(k, "Address")) snprintf(d->addr, sizeof d->addr, "%s", s);
			else if (!strcmp(k, "Name")) clean(d->name, sizeof d->name, s);        /* not Alias: without a name that is the address */
			else if (!strcmp(k, "Icon")) { snprintf(d->icon, sizeof d->icon, "%s", s); if (!strncmp(s, "input-", 6)) d->hid = true; }
		} else if (t == DBUS_TYPE_BOOLEAN) {
			dbus_message_iter_get_basic(&v, &b);
			if (!strcmp(k, "Paired")) d->paired = b; else if (!strcmp(k, "Connected")) d->on = b;
		} else if (t == DBUS_TYPE_INT16 && !strcmp(k, "RSSI")) { dbus_message_iter_get_basic(&v, &r); d->rssi = r; d->seen = true; }
		else if (t == DBUS_TYPE_ARRAY && !strcmp(k, "UUIDs")) {
			DBusMessageIter u; dbus_message_iter_recurse(&v, &u);
			for (; dbus_message_iter_get_arg_type(&u) == DBUS_TYPE_STRING; dbus_message_iter_next(&u)) { dbus_message_iter_get_basic(&u, &s); if (!strncmp(s, "00001124-", 9) || !strncmp(s, "00001812-", 9)) d->hid = true; }
		}
	}
}
static void got_objects(DBusMessage *r, char *p);
static void ask_objects(void) { simple("/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects", CALL_MS, got_objects); }
static void added(const char *path, DBusMessageIter *ifs)      /* the interfaces of an object with their properties */
{
	for (; dbus_message_iter_get_arg_type(ifs) == DBUS_TYPE_DICT_ENTRY; dbus_message_iter_next(ifs)) {
		DBusMessageIter e, d; const char *i;
		dbus_message_iter_recurse(ifs, &e); dbus_message_iter_get_basic(&e, &i); dbus_message_iter_next(&e); dbus_message_iter_recurse(&e, &d);
		if (!strcmp(i, BZ ".Adapter1") && !*s_ad) { snprintf(s_ad, sizeof s_ad, "%s", path); set_bool(s_ad, BZ ".Adapter1", "Powered", true); say("A 1"); }
		else if (!strcmp(i, BZ ".Device1")) {
			dev_t_ *v = by_path(path);
			if (!v) { if (s_n == DEVS) continue; v = &s_dev[s_n++]; memset(v, 0, sizeof *v); snprintf(v->path, sizeof v->path, "%s", path); }
			device_props(v, &d); show(v);
		}
	}
}
static void got_objects(DBusMessage *r, char *p)
{
	(void)p; DBusMessageIter a, o; bool ok = r && dbus_message_get_type(r) != DBUS_MESSAGE_TYPE_ERROR && dbus_message_iter_init(r, &a) && dbus_message_iter_get_arg_type(&a) == DBUS_TYPE_ARRAY;
	if (ok) for (dbus_message_iter_recurse(&a, &o); dbus_message_iter_get_arg_type(&o) == DBUS_TYPE_DICT_ENTRY; dbus_message_iter_next(&o)) {
		DBusMessageIter e, i; const char *path; dbus_message_iter_recurse(&o, &e); dbus_message_iter_get_basic(&e, &path); dbus_message_iter_next(&e); dbus_message_iter_recurse(&e, &i); added(path, &i);
	}
	if (!*s_ad) say("A 0");
	DBusMessage *m = msg("/org/bluez", BZ ".AgentManager1", "RegisterAgent"); const char *ag = AGENT, *can = "KeyboardDisplay";
	dbus_message_append_args(m, DBUS_TYPE_OBJECT_PATH, &ag, DBUS_TYPE_STRING, &can, DBUS_TYPE_INVALID);
	if (ok) call(m, CALL_MS, NULL, "/"); else dbus_message_unref(m);
	scan_now();
}

/* -- pairing: pair, trust (so that it may come back by itself), connect -- */
static void finish(const char *t) { *s_busy = 0; say("N %s", t); scan_now(); }
static const char *why(DBusMessage *r)
{
	const char *e = r ? dbus_message_get_error_name(r) : NULL; if (!e) return "It does not answer. Is it switched on and near?";
	if (strstr(e, "AuthenticationFailed") || strstr(e, "AuthenticationRejected") || strstr(e, "AuthenticationCanceled")) return "It refused. Hold its pairing button and try again";
	if (strstr(e, "NotReady")) return "Bluetooth is not ready";
	return "It does not answer. Is it switched on and near?";
}
static void connected(DBusMessage *r, char *p)
{
	if (strcmp(p, s_busy)) return;
	bool bad = !r || dbus_message_get_type(r) == DBUS_MESSAGE_TYPE_ERROR; const char *e = bad && r ? dbus_message_get_error_name(r) : NULL;
	finish(bad && !(e && strstr(e, "AlreadyConnected")) ? why(r) : "");
}
static void join(const char *path) { set_bool(path, BZ ".Device1", "Trusted", true); simple(path, BZ ".Device1", "Connect", PAIR_MS, connected); }
static void paired(DBusMessage *r, char *p)
{
	if (strcmp(p, s_busy)) return;
	bool bad = !r || dbus_message_get_type(r) == DBUS_MESSAGE_TYPE_ERROR; const char *e = bad && r ? dbus_message_get_error_name(r) : NULL;
	if (bad && !(e && strstr(e, "AlreadyExists"))) { if (!r || (e && strstr(e, "NoReply"))) simple(p, BZ ".Device1", "CancelPairing", CALL_MS, NULL); finish(why(r)); return; }
	join(p);
}
static void command(char *l)
{
	char *a = strchr(l, ' '); if (!a) return;
	*a++ = 0;
	if (!strcmp(l, "scan")) { s_scan = *a == '1'; scan_now(); return; }
	dev_t_ *d = by_addr(a); if (!d || !*s_ad) return;
	if (!strcmp(l, "forget")) {
		DBusMessage *m = msg(s_ad, BZ ".Adapter1", "RemoveDevice"); const char *p = d->path; dbus_message_append_args(m, DBUS_TYPE_OBJECT_PATH, &p, DBUS_TYPE_INVALID); call(m, CALL_MS, NULL, "/"); return;
	}
	if (*s_busy) return;
	snprintf(s_busy, sizeof s_busy, "%s", d->path); scan_now();
	if (!strcmp(l, "pair")) simple(d->path, BZ ".Device1", "Pair", PAIR_MS, paired); else join(d->path);
}

/* -- what comes from BlueZ -- */
static DBusHandlerResult agent(DBusMessage *m)                 /* only the device that somebody chose here may pair */
{
	const char *f = dbus_message_get_member(m), *p = "", *s; dbus_uint32_t n = 0; DBusMessage *r = NULL;
	if (!strcmp(f, "Release") || !strcmp(f, "Cancel")) r = dbus_message_new_method_return(m);
	else {
		DBusMessageIter a; if (dbus_message_iter_init(m, &a) && dbus_message_iter_get_arg_type(&a) == DBUS_TYPE_OBJECT_PATH) dbus_message_iter_get_basic(&a, &p);
		dev_t_ *d = by_path(p); bool known = d && d->paired && !strcmp(f, "AuthorizeService");
		if (known || (*s_busy && !strcmp(p, s_busy))) {
			dbus_message_iter_next(&a); int t = dbus_message_iter_get_arg_type(&a); r = dbus_message_new_method_return(m);
			if (!strcmp(f, "DisplayPinCode") && t == DBUS_TYPE_STRING) { dbus_message_iter_get_basic(&a, &s); say("K %.16s", s); }
			else if (!strcmp(f, "DisplayPasskey") && t == DBUS_TYPE_UINT32) { dbus_message_iter_get_basic(&a, &n); say("K %06u", n); }
			else if (!strcmp(f, "RequestPinCode")) { s = "0000"; dbus_message_append_args(r, DBUS_TYPE_STRING, &s, DBUS_TYPE_INVALID); say("K %s", s); }
			else if (!strcmp(f, "RequestPasskey")) { dbus_message_append_args(r, DBUS_TYPE_UINT32, &n, DBUS_TYPE_INVALID); say("K 000000"); }
		} else r = dbus_message_new_error(m, BZ ".Error.Rejected", "nobody asked for it");
	}
	dbus_connection_send(s_c, r, NULL); dbus_message_unref(r); return DBUS_HANDLER_RESULT_HANDLED;
}
static DBusHandlerResult filter(DBusConnection *c, DBusMessage *m, void *u)
{
	(void)c; (void)u; const char *path = dbus_message_get_path(m), *i = NULL, *o; DBusMessageIter a, x;
	if (dbus_message_get_type(m) == DBUS_MESSAGE_TYPE_METHOD_CALL && path && !strcmp(path, AGENT) && dbus_message_has_interface(m, BZ ".Agent1")) return agent(m);
	if (dbus_message_is_signal(m, DBUS_INTERFACE_LOCAL, "Disconnected")) exit(1);
	if (dbus_message_is_signal(m, "org.freedesktop.DBus.ObjectManager", "InterfacesAdded") && dbus_message_iter_init(m, &a)) {
		dbus_message_iter_get_basic(&a, &o); dbus_message_iter_next(&a); dbus_message_iter_recurse(&a, &x); added(o, &x); scan_now();
	} else if (dbus_message_is_signal(m, "org.freedesktop.DBus.ObjectManager", "InterfacesRemoved") && dbus_message_iter_init(m, &a)) {
		dbus_message_iter_get_basic(&a, &o); dbus_message_iter_next(&a); dbus_message_iter_recurse(&a, &x);
		for (; dbus_message_iter_get_arg_type(&x) == DBUS_TYPE_STRING; dbus_message_iter_next(&x)) {
			dbus_message_iter_get_basic(&x, &i); dev_t_ *d = by_path(o);
			if (!strcmp(i, BZ ".Device1") && d) { if (d->told) say("X %s", d->addr); if (!strcmp(o, s_busy)) finish("It is gone. Try again"); *d = s_dev[--s_n]; }
			else if (!strcmp(i, BZ ".Adapter1") && !strcmp(o, s_ad)) { *s_ad = 0; s_scanning = false; say("A 0"); }
		}
	} else if (dbus_message_is_signal(m, PROPS, "PropertiesChanged") && dbus_message_iter_init(m, &a)) {
		dbus_message_iter_get_basic(&a, &i); dbus_message_iter_next(&a); dbus_message_iter_recurse(&a, &x); dev_t_ *d = by_path(path);
		if (d && !strcmp(i, BZ ".Device1")) { device_props(d, &x); show(d); }
	} else if (dbus_message_is_signal(m, DBUS_INTERFACE_DBUS, "NameOwnerChanged")) exit(1);       /* bluetoothd came or went: begin again */
	return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
}

int main(void)
{
	char b[400]; size_t n = 0; DBusError e; dbus_error_init(&e);
	prctl(PR_SET_PDEATHSIG, SIGTERM);
	if (!(s_c = dbus_bus_get_private(DBUS_BUS_SYSTEM, &e))) { fprintf(stderr, "lx-bt: %s\n", e.message); return 1; }
	dbus_connection_set_exit_on_disconnect(s_c, FALSE); dbus_connection_add_filter(s_c, filter, NULL, NULL);
	dbus_bus_add_match(s_c, "type='signal',sender='" BZ "'", NULL); dbus_bus_add_match(s_c, "type='signal',sender='org.freedesktop.DBus',member='NameOwnerChanged',arg0='" BZ "'", NULL);
	ask_objects();
	int fd; if (!dbus_connection_get_unix_fd(s_c, &fd)) return 1;
	for (;;) {
		while (dbus_connection_dispatch(s_c) == DBUS_DISPATCH_DATA_REMAINS) {}
		dbus_connection_flush(s_c);
		struct pollfd p[2] = { { fd, POLLIN, 0 }, { 0, POLLIN, 0 } };
		int r = poll(p, 2, s_retry ? 2000 : 30000);        /* 30 s: a call may have timed out, libdbus notices when it reads */
		if (r < 0 && errno != EINTR) return 1;
		if (!r && s_retry) { s_retry = false; scan_now(); }
		if (p[1].revents) {
			ssize_t k = read(0, b + n, sizeof b - 1 - n); if (k <= 0) break;     /* lx-core is done with us */
			n += k; b[n] = 0; char *l;
			while ((l = strchr(b, '\n'))) { *l = 0; command(b); memmove(b, l + 1, n - (l + 1 - b) + 1); n -= l + 1 - b; }
			if (n == sizeof b - 1) n = 0;
		}
		if (!dbus_connection_read_write(s_c, 0)) return 1;
	}
	if (*s_busy) { simple(s_busy, BZ ".Device1", "CancelPairing", CALL_MS, NULL); }
	if (s_scanning) simple(s_ad, BZ ".Adapter1", "StopDiscovery", CALL_MS, NULL);
	dbus_connection_flush(s_c); dbus_connection_close(s_c);
	return 0;
}
