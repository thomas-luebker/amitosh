/* Host shim: bsdsocket.library calls become the simulated sockets of tests/nat_test.cpp */
#ifndef NAT_BSDSOCKET_SHIM_H
#define NAT_BSDSOCKET_SHIM_H

#include <sys/types.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/ioctl.h>
#include <sys/errno.h>
#include <netinet/in.h>
#include <netdb.h>

#define tv_secs tv_sec
#define tv_micro tv_usec

#define socket sim_socket
#define connect sim_connect
#define send sim_send
#define recv sim_recv
#define sendto sim_sendto
#define recvfrom sim_recvfrom
#define shutdown sim_shutdown
#define getsockopt sim_getsockopt
#define gethostbyname sim_gethostbyname

int sim_socket(int domain, int type, int proto);
int sim_connect(int s, const struct sockaddr *sa, socklen_t len);
ssize_t sim_send(int s, const void *buf, size_t len, int flags);
ssize_t sim_recv(int s, void *buf, size_t len, int flags);
ssize_t sim_sendto(int s, const void *buf, size_t len, int flags, const struct sockaddr *to, socklen_t tl);
ssize_t sim_recvfrom(int s, void *buf, size_t len, int flags, struct sockaddr *from, socklen_t *fl);
int sim_shutdown(int s, int how);
int sim_getsockopt(int s, int level, int name, void *val, socklen_t *len);
struct hostent *sim_gethostbyname(const char *name);
LONG CloseSocket(LONG s);
LONG IoctlSocket(LONG s, ULONG req, void *arg);
LONG WaitSelect(LONG n, fd_set *r, fd_set *w, fd_set *e, struct timeval *tv, ULONG *sigs);

#endif
