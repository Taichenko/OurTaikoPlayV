#include "sock.h"

#include <string.h>

#ifdef __vita__

#include <psp2/kernel/threadmgr.h>
#include <psp2/net/net.h>

static int result(int n) {
  if (n >= 0) return n;
  return n == (int)SCE_NET_ERROR_EAGAIN || n == (int)SCE_NET_ERROR_EINPROGRESS ? SOCK_AGAIN : SOCK_FAILED;
}

static void watch(Sock* s, int op, int to_write) {
  SceNetEpollEvent event;
  memset(&event, 0, sizeof event);
  event.events = SCE_NET_EPOLLIN | (to_write ? SCE_NET_EPOLLOUT : 0);
  sceNetEpollControl(s->poll, op, s->id, &event);
  s->writes = to_write;
}

int sock_connect(Sock* s, const char* host, int port) {
  s->id = s->poll = -1;
  SceNetSockaddrIn to;
  memset(&to, 0, sizeof to);
  to.sin_len = sizeof to;
  to.sin_family = SCE_NET_AF_INET;
  to.sin_port = sceNetHtons((unsigned short)port);
  if (sceNetInetPton(SCE_NET_AF_INET, host, &to.sin_addr) <= 0) {
    const int resolver = sceNetResolverCreate("otpv_live", NULL, 0);
    if (resolver < 0) return SOCK_FAILED;
    const int error = sceNetResolverStartNtoa(resolver, host, &to.sin_addr, 0, 0, 0);
    sceNetResolverDestroy(resolver);
    if (error < 0) return SOCK_FAILED;
  }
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
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

static int result(ssize_t n) {
  if (n >= 0) return (int)n;
  return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR || errno == EINPROGRESS ? SOCK_AGAIN : SOCK_FAILED;
}

int sock_connect(Sock* s, const char* host, int port) {
  s->id = s->poll = -1;
  signal(SIGPIPE, SIG_IGN);
  const struct hostent* found = gethostbyname(host);  // IPv4 alone, as the console
  if (!found || found->h_addrtype != AF_INET) return SOCK_FAILED;
  struct sockaddr_in to;
  memset(&to, 0, sizeof to);
  to.sin_family = AF_INET;
  to.sin_port = htons((unsigned short)port);
  memcpy(&to.sin_addr, found->h_addr_list[0], 4);
  if ((s->id = socket(AF_INET, SOCK_STREAM, 0)) < 0) return SOCK_FAILED;
  const int on = 1;
  fcntl(s->id, F_SETFL, O_NONBLOCK);
  setsockopt(s->id, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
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
int sock_write(Sock* s, const void* data, size_t size) { return result(send(s->id, data, size, 0)); }

void sock_wait(Sock* s, int to_write, int ms) {
  struct pollfd look = {s->id, (short)(POLLIN | (to_write ? POLLOUT : 0)), 0};
  poll(&look, 1, ms);
}

void sock_close(Sock* s) {
  if (s->id >= 0) close(s->id);
  s->id = -1;
}

#endif
