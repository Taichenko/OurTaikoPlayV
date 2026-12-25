// TLS 1.3 with OpenSSL 1.1.1 before grpc_server.py's plain port, as Python's own ssl may end at 1.2 (macOS's does).
//   grpc_tls13_front <port behind> <cert.pem> <key.pem>      prints the port it listens on
#include <arpa/inet.h>
#include <fcntl.h>
#include <openssl/ssl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static SSL_CTX* g_context;
static struct sockaddr_in g_behind;

static int h2(SSL* s, const unsigned char** out, unsigned char* size, const unsigned char* in, unsigned n, void* user) {
  (void)s, (void)user;
  return SSL_select_next_proto((unsigned char**)out, size, (const unsigned char*)"\2h2", 3, in, n) == OPENSSL_NPN_NEGOTIATED
             ? SSL_TLSEXT_ERR_OK : SSL_TLSEXT_ERR_ALERT_FATAL;
}

static void* serve(void* user) {
  const int front = (int)(intptr_t)user, back = socket(AF_INET, SOCK_STREAM, 0);
  SSL* s = SSL_new(g_context);
  SSL_set_fd(s, front);
  char a[16384], b[16384];
  int n;
  if (SSL_accept(s) == 1 && !connect(back, (struct sockaddr*)&g_behind, sizeof g_behind)) {
    fcntl(front, F_SETFL, O_NONBLOCK);
    for (;;) {
      struct pollfd p[2] = {{front, POLLIN, 0}, {back, POLLIN, 0}};
      poll(p, 2, -1);
      while ((n = SSL_read(s, a, sizeof a)) > 0) if (write(back, a, (size_t)n) != n) goto over;
      if (SSL_get_error(s, n) != SSL_ERROR_WANT_READ) break;
      if (!p[1].revents) continue;
      if ((n = (int)read(back, b, sizeof b)) <= 0) break;
      // Nothing is read meanwhile: enough for a test whose client always reads.
      for (int done; (done = SSL_write(s, b, n)) <= 0; poll(&(struct pollfd){front, POLLOUT, 0}, 1, 100))
        if (SSL_get_error(s, done) != SSL_ERROR_WANT_WRITE) goto over;
    }
  }
over:
  SSL_free(s);
  close(front), close(back);
  return NULL;
}

int main(int argc, char** argv) {
  if (argc != 4) return 2;
  signal(SIGPIPE, SIG_IGN);
  g_context = SSL_CTX_new(TLS_server_method());
  SSL_CTX_set_min_proto_version(g_context, TLS1_3_VERSION);
  SSL_CTX_set_alpn_select_cb(g_context, h2, NULL);
  if (SSL_CTX_use_certificate_file(g_context, argv[2], SSL_FILETYPE_PEM) != 1 ||
      SSL_CTX_use_PrivateKey_file(g_context, argv[3], SSL_FILETYPE_PEM) != 1) return 1;
  g_behind = (struct sockaddr_in){.sin_family = AF_INET, .sin_port = htons((unsigned short)atoi(argv[1])), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  struct sockaddr_in at = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  socklen_t size = sizeof at;
  const int listener = socket(AF_INET, SOCK_STREAM, 0);
  if (bind(listener, (struct sockaddr*)&at, size) || listen(listener, 16) || getsockname(listener, (struct sockaddr*)&at, &size)) return 1;
  printf("%d\n", ntohs(at.sin_port));
  fflush(stdout);
  for (int one; (one = accept(listener, NULL, NULL)) >= 0;) {
    pthread_t thread;
    if (!pthread_create(&thread, NULL, serve, (void*)(intptr_t)one)) pthread_detach(thread);
  }
  return 0;
}
