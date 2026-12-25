// A TCP socket that never blocks, but for the name's lookup. On the console the calls are sceNet's own: newlib's poll and
// select make and destroy an epoll object of the kernel at every call.
#ifndef SOCK_H
#define SOCK_H

#include <stddef.h>

enum { SOCK_CLOSED = 0, SOCK_AGAIN = -1, SOCK_FAILED = -2 };

typedef struct { int id, poll, writes; } Sock;

int sock_connect(Sock* s, const char* host, int port);  // 0, or SOCK_FAILED; the connection is under way
int sock_connected(Sock* s);                            // 1, SOCK_AGAIN or SOCK_FAILED
int sock_read(Sock* s, void* data, size_t size);        // bytes, or one of the above
int sock_write(Sock* s, const void* data, size_t size);
void sock_wait(Sock* s, int to_write, int ms);          // until it can be read (or written), or `ms` are over
void sock_close(Sock* s);

#endif  // SOCK_H
