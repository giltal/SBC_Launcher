/* lx-ctl [-s socket] command [words]: gives lx-core one command and prints the answer.
 * run <file> [args]: prints the app's log, then "END ..."; exit status 0 if the app ran at all.
 * stop [grace ms], freeze, thaw, shot <file.png>, record <file.wav> <seconds>, volume <percent>, status, quit
 * log: what every app says from now on; crash [clear]: how the last one crashed; info: board and screen
 * home: the file with the board's address has changed; card: the card has come, read it; screen: what the launcher shows, as text
 * inputs: what is connected; input ...: see input_inject() */
#include "lx_proto.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/un.h>
int main(int c, char **v)
{
	const char *s = "/run/lx-core.sock"; int i = 1; char b[8192]; size_t n = 0;
	if (c > 2 && !strcmp(v[1], "-s")) { s = v[2]; i = 3; }
	if (i >= c) { fprintf(stderr, "usage: lx-ctl [-s socket] run|stop|freeze|thaw|shot|record|volume|status|info|log|crash|home|card|screen|inputs|input|quit [words]\n"); return 2; }
	struct sockaddr_un a = { .sun_family = AF_UNIX }; snprintf(a.sun_path, sizeof a.sun_path, "%s", s);
	int fd = socket(AF_UNIX, SOCK_SEQPACKET, 0), run = !strcmp(v[i], "run"), log = !strcmp(v[i], "log");
	if (fd < 0 || connect(fd, (void *)&a, sizeof a)) { perror(s); return 2; }
	static char abs[4096];                                          /* the app starts in another folder */
	if (run && i + 1 < c && realpath(v[i + 1], abs)) v[i + 1] = abs;
	for (; i < c; i++) { size_t l = strlen(v[i]) + 1; if (n + l > sizeof b - 1) return 2; memcpy(b + n, v[i], l); n += l; }
	if (send(fd, b, n, MSG_NOSIGNAL) < 0) { perror("send"); return 2; }
	setvbuf(stdout, NULL, _IOLBF, 0);
	for (;;) {
		ssize_t r = recv(fd, b, sizeof b - 1, 0);
		if (r <= 0) { fprintf(stderr, "lx-core is gone\n"); return 2; }
		b[r] = 0;
		if (*b == 'X') { fprintf(stderr, "lx-core: %s\n", b + 1); return 1; }
		if (*b == 'S') continue;                               /* it has started */
		printf("%s%s\n", *b == 'B' ? "START " : *b == 'E' ? "END " : "", b + 1);
		if (!log && (*b == 'E' || !run)) return 0;
	}
}
