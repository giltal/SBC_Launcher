/* lx-core <-> lx-run: one SOCK_SEQPACKET packet per message, at most one descriptor beside it.
 * Both programs come from one build, so a version mismatch is an error, not something to negotiate.
 * lx-core trusts nothing in a message from the app's side. */
#pragma once
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <stdint.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

#define LX_PROTO_VERSION 2
#define LX_MAX_BUFFERS   16          /* per app, all surfaces together */
#define LX_FD_SOCKET     3           /* descriptors lx-run starts with */
#define LX_FD_DRM        4           /* not there on the headless backend */

enum {                               /* direction, descriptor */
	LX_WELCOME = 1,              /* core, input state (lx_shm.h): before anything else */
	LX_HELLO,                    /* run: the app is loaded, main() comes next */
	LX_FAIL,                     /* run: could not start the app; text says why */
	LX_BUFFER_ADD,               /* run, dma-buf or sealed memfd */
	LX_BUFFER_DROP,              /* run: lx-core lets go of it when it is off the screen */
	LX_PRESENT,                  /* run, optional fence */
	LX_RELEASED,                 /* core: the app may draw into it again */
	LX_EXIT_REQUEST,             /* core */
	LX_EXIT,                     /* run: main() has returned; all 32 bits of its value */
	LX_AUDIO_OPEN,               /* run, sealed memfd with an lx_ring_t */
	LX_AUDIO_CLOSE,              /* run */
	LX_RUMBLE,                   /* run */
};
enum { LX_START_CANNOT_LOAD = 124, LX_START_MISSING_IFACE = 125, LX_START_NOT_MODULE = 126 };   /* exit status after FAIL */

typedef struct {
	uint32_t type;
	union {
		struct { uint32_t version; uint16_t width, height, refresh_hz, max_upscale; uint64_t mem_limit; char board[32]; uint32_t audio_rate; } welcome;
		struct { uint32_t version, flags; char id[32], name[32], app_version[16]; } hello;
		struct { char text[200]; } fail;
		struct { uint32_t id, width, height, stride, offset, format; uint64_t modifier; } add;     /* format: DRM fourcc */
		struct { uint32_t id; } buf;
		struct { uint32_t id; uint16_t width, height; uint8_t scale, interval; } present;     /* the picture's own size: the
		                                                  buffer is larger if lx-run doubled its pixels */
		struct { uint32_t id, reserved; int64_t shown_us; } released;     /* 0 = never shown */
		struct { uint32_t grace_ms; } exit_request;
		struct { int32_t code; } exit;
		struct { uint32_t id, rate, frames; } audio;
		struct { uint32_t player, ms; uint16_t strong, weak; } rumble;
	};
} lx_msg_t;

static inline int lx_send(int s, const lx_msg_t *m, int fd, int flags)
{
	union { char b[CMSG_SPACE(sizeof(int))]; struct cmsghdr h; } c;
	struct iovec v = { (void *)m, sizeof *m };
	struct msghdr h = { .msg_iov = &v, .msg_iovlen = 1 };
	if (fd >= 0) {
		memset(&c, 0, sizeof c);
		h.msg_control = c.b; h.msg_controllen = sizeof c.b;
		struct cmsghdr *p = CMSG_FIRSTHDR(&h);
		p->cmsg_level = SOL_SOCKET; p->cmsg_type = SCM_RIGHTS; p->cmsg_len = CMSG_LEN(sizeof(int));
		memcpy(CMSG_DATA(p), &fd, sizeof fd);
	}
	return sendmsg(s, &h, MSG_NOSIGNAL | flags) == (ssize_t)sizeof *m ? 0 : -1;
}

/* 1 = got one, 0 = the other side is gone, -1 = error (errno) or a malformed packet (errno = EBADMSG).
 * *fd is -1 if none came along; otherwise it is the caller's to close. */
static inline int lx_recv(int s, lx_msg_t *m, int *fd, int flags)
{
	union { char b[CMSG_SPACE(sizeof(int))]; struct cmsghdr h; } c;
	struct iovec v = { m, sizeof *m };
	struct msghdr h = { .msg_iov = &v, .msg_iovlen = 1, .msg_control = c.b, .msg_controllen = sizeof c.b };
	ssize_t n = recvmsg(s, &h, MSG_CMSG_CLOEXEC | flags);
	*fd = -1;
	if (n <= 0) return n ? -1 : 0;
	struct cmsghdr *p = CMSG_FIRSTHDR(&h);
	if (p && p->cmsg_level == SOL_SOCKET && p->cmsg_type == SCM_RIGHTS) memcpy(fd, CMSG_DATA(p), sizeof *fd);
	if (n != (ssize_t)sizeof *m || (h.msg_flags & (MSG_TRUNC | MSG_CTRUNC))) {
		if (*fd >= 0) close(*fd);
		*fd = -1; errno = EBADMSG;
		return -1;
	}
	return 1;
}
