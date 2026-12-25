#include "sock.h"

#include <string.h>

enum { NOBODY = -1, STOPPING = -2 };  // Sock.looking, when it is no resolver's id

void sock_make(Sock* s) {
  memset(s, 0, sizeof *s);
  s->id = s->poll = -1;
  atomic_init(&s->looking, NOBODY);
}

#ifdef __vita__

#include <psp2/kernel/threadmgr.h>
#include <psp2/net/net.h>

static int result(int n) {
  if (n >= 0) return n;
  return n == (int)SCE_NET_ERROR_EAGAIN || n == (int)SCE_NET_ERROR_EINPROGRESS || n == (int)SCE_NET_ERROR_EINTR ? SOCK_AGAIN : SOCK_FAILED;
}

static void watch(Sock* s, int op, int to_write) {
  SceNetEpollEvent event;
  memset(&event, 0, sizeof event);
  event.events = SCE_NET_EPOLLIN | (to_write ? SCE_NET_EPOLLOUT : 0);
  sceNetEpollControl(s->poll, op, s->id, &event);
  s->writes = to_write;
}

void sock_stop(Sock* s) {
  atomic_store(&s->stopped, 1);
  int resolver = atomic_load(&s->looking);
  if (resolver < 0 || !atomic_compare_exchange_strong(&s->looking, &resolver, STOPPING)) return;
  sceNetResolverAbort(resolver, SCE_NET_RESOLVER_ABORT_FLAG_NTOA_PRESERVATION);  // also if it has not begun yet
  atomic_store(&s->looking, resolver);
}

static int look_up(Sock* s, const char* host, SceNetInAddr* to, double sec) {
  const int resolver = sceNetResolverCreate("otpv_live", NULL, 0);
  if (resolver < 0) return 0;
  atomic_store(&s->looking, resolver);
  const int error = atomic_load(&s->stopped) ? -1 : sceNetResolverStartNtoa(resolver, host, to, (int)(sec * 1e6), 0, 0);
  // Not while sock_stop has it: its number may be another resolver's right after.
  for (int mine = resolver; !atomic_compare_exchange_strong(&s->looking, &mine, NOBODY); mine = resolver) sceKernelDelayThread(500);
  sceNetResolverDestroy(resolver);
  return error >= 0;
}

int sock_connect(Sock* s, const char* host, int port, double sec) {
  SceNetSockaddrIn to;
  memset(&to, 0, sizeof to);
  to.sin_len = sizeof to;
  to.sin_family = SCE_NET_AF_INET;
  to.sin_port = sceNetHtons((unsigned short)port);
  if (sceNetInetPton(SCE_NET_AF_INET, host, &to.sin_addr) <= 0 && !look_up(s, host, &to.sin_addr, sec)) return SOCK_FAILED;
  s->id = sceNetSocket("otpv_live", SCE_NET_AF_INET, SCE_NET_SOCK_STREAM, 0);
  s->poll = sceNetEpollCreate("otpv_live", 0);
  if (s->id < 0 || s->poll < 0) return sock_close(s), SOCK_FAILED;
  const int on = 1;
  sceNetSetsockopt(s->id, SCE_NET_SOL_SOCKET, SCE_NET_SO_NBIO, &on, sizeof on);
  sceNetSetsockopt(s->id, SCE_NET_IPPROTO_TCP, SCE_NET_TCP_NODELAY, &on, sizeof on);
  const int error = result(sceNetConnect(s->id, (SceNetSockaddr*)&to, sizeof to));
  if (error == SOCK_FAILED) return sock_close(s), SOCK_FAILED;
  watch(s, SCE_NET_EPOLL_CTL_ADD, 1);
  return 0;
}

int sock_connected(Sock* s) {
  SceNetEpollEvent event;
  if (sceNetEpollWait(s->poll, &event, 1, 0) <= 0) return SOCK_AGAIN;
  int error = 0;
  unsigned size = sizeof error;
  return sceNetGetsockopt(s->id, SCE_NET_SOL_SOCKET, SCE_NET_SO_ERROR, &error, &size) < 0 || error ? SOCK_FAILED : 1;
}

int sock_read(Sock* s, void* data, size_t size) { return result(sceNetRecv(s->id, data, size, 0)); }
int sock_write(Sock* s, const void* data, size_t size) { return result(sceNetSend(s->id, data, size, 0)); }

void sock_wait(Sock* s, int to_write, int ms) {
  if (s->writes != to_write) watch(s, SCE_NET_EPOLL_CTL_MOD, to_write);
  SceNetEpollEvent event;
  if (sceNetEpollWait(s->poll, &event, 1, ms * 1000) < 0) sceKernelDelayThread((SceUInt)ms * 1000);
}

void sock_close(Sock* s) {
  if (s->poll >= 0) sceNetEpollDestroy(s->poll);
  if (s->id >= 0) sceNetSocketClose(s->id);
  s->id = s->poll = -1;
}

#else

#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0  // SO_NOSIGPIPE does it there
#endif

static int result(ssize_t n) {
  if (n >= 0) return (int)n;
  return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR || errno == EINPROGRESS ? SOCK_AGAIN : SOCK_FAILED;
}

void sock_stop(Sock* s) { atomic_store(&s->stopped, 1); }

int sock_connect(Sock* s, const char* host, int port, double sec) {
  (void)sec;
  struct addrinfo ask, *found = NULL;
  memset(&ask, 0, sizeof ask);
  ask.ai_family = AF_INET;  // alone, as on the console
  ask.ai_socktype = SOCK_STREAM;
  if (getaddrinfo(host, NULL, &ask, &found) || !found) return SOCK_FAILED;
  struct sockaddr_in to;
  memcpy(&to, found->ai_addr, sizeof to);
  freeaddrinfo(found);
  if (atomic_load(&s->stopped)) return SOCK_FAILED;
  to.sin_port = htons((unsigned short)port);
  if ((s->id = socket(AF_INET, SOCK_STREAM, 0)) < 0) return SOCK_FAILED;
  const int on = 1;
  fcntl(s->id, F_SETFL, O_NONBLOCK);
  setsockopt(s->id, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
#ifdef SO_NOSIGPIPE
  setsockopt(s->id, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
  if (result(connect(s->id, (struct sockaddr*)&to, sizeof to)) == SOCK_FAILED) return sock_close(s), SOCK_FAILED;
  return 0;
}

int sock_connected(Sock* s) {
  struct pollfd look = {s->id, POLLOUT, 0};
  if (poll(&look, 1, 0) <= 0) return SOCK_AGAIN;
  int error = 0;
  socklen_t size = sizeof error;
  return getsockopt(s->id, SOL_SOCKET, SO_ERROR, &error, &size) || error ? SOCK_FAILED : 1;
}

int sock_read(Sock* s, void* data, size_t size) { return result(recv(s->id, data, size, 0)); }
int sock_write(Sock* s, const void* data, size_t size) { return result(send(s->id, data, size, MSG_NOSIGNAL)); }

void sock_wait(Sock* s, int to_write, int ms) {
  struct pollfd look = {s->id, (short)(POLLIN | (to_write ? POLLOUT : 0)), 0};
  poll(&look, 1, ms);
}

void sock_close(Sock* s) {
  if (s->id >= 0) close(s->id);
  s->id = -1;
}

#endif
