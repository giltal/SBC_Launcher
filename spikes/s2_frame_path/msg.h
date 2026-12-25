/* Messages between draw and show: one SOCK_SEQPACKET packet each, at most one descriptor beside it. */
#pragma once
#include <stdint.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

enum { BUFFER_ADD = 1, PRESENT, RELEASED };
struct msg { uint32_t type, index, width, height, format, stride, offset, frame; uint64_t modifier; };

static inline int msg_send(int s, const struct msg *m, int fd)
{
	char c[CMSG_SPACE(sizeof(int))] = {0};
	struct iovec v = { (void *)m, sizeof *m };
	struct msghdr h = { .msg_iov = &v, .msg_iovlen = 1 };
	if (fd >= 0) {
		h.msg_control = c; h.msg_controllen = sizeof c;
		struct cmsghdr *p = CMSG_FIRSTHDR(&h);
		p->cmsg_level = SOL_SOCKET; p->cmsg_type = SCM_RIGHTS; p->cmsg_len = CMSG_LEN(sizeof(int));
		memcpy(CMSG_DATA(p), &fd, sizeof fd);
	}
	return sendmsg(s, &h, MSG_NOSIGNAL) == sizeof *m ? 0 : -1;
}

/* 1 = got one, 0 = the other side is gone, -1 = error. *fd is -1 if none came along. */
static inline int msg_recv(int s, struct msg *m, int *fd)
{
	char c[CMSG_SPACE(sizeof(int))];
	struct iovec v = { m, sizeof *m };
	struct msghdr h = { .msg_iov = &v, .msg_iovlen = 1, .msg_control = c, .msg_controllen = sizeof c };
	ssize_t n = recvmsg(s, &h, MSG_CMSG_CLOEXEC);
	*fd = -1;
	if (n == 0) return 0;
	if (n < 0) return -1;
	struct cmsghdr *p = CMSG_FIRSTHDR(&h);
	if (p && p->cmsg_type == SCM_RIGHTS) memcpy(fd, CMSG_DATA(p), sizeof *fd);
	if (n != sizeof *m) { if (*fd >= 0) close(*fd); return -1; }
	return 1;
}
