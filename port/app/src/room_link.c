#include "room_link.h"

#include <stdlib.h>
#include <string.h>

#ifdef __vita__
struct x509_store_st* net_trusted(void);  // net.h is C++
struct x509_store_st* (*room_certificates)(void) = net_trusted;
#else
struct x509_store_st* (*room_certificates)(void);
#endif

struct RoomLink {
  GrpcLine* line;
  int stream;
};

int room_address(const char* url, char* host, size_t size, int* port, int* tls) {
  *tls = !strncmp(url, "https://", 8);
  if (!*tls && strncmp(url, "http://", 7)) return 0;
  const char* from = url + (*tls ? 8 : 7);
  const size_t length = strcspn(from, ":/?#@");
  if (!length || length >= size) return 0;
  memcpy(host, from, length);
  host[length] = 0;
  for (const char* c = host; *c; ++c)
    if (*c <= ' ' || *c >= 0x7F) return 0;
  *port = *tls ? 443 : 80;
  const char* rest = from + length;
  if (*rest == ':') {
    char* end;
    if (rest[1] < '0' || rest[1] > '9') return 0;
    const long number = strtol(rest + 1, &end, 10);
    if (number < 1 || number > 65535) return 0;
    *port = (int)number;
    rest = end;
  }
  if (*rest && strcmp(rest, "/")) return 0;
  return *tls || !strcmp(host, "127.0.0.1") || !strcmp(host, "localhost");
}

int room_line_options(const char* url, size_t max_send, char* host, size_t size, GrpcLineOptions* out) {
  int tls;
  memset(out, 0, sizeof *out);
  if (!room_address(url, host, size, &out->port, &tls) || (tls && !room_certificates)) return 0;
  out->host = host;
  out->certificates = tls ? room_certificates : NULL;
  out->user_agent = "OurTaikoPlay (PS Vita)";  // net.cpp's
  out->connect_sec = 15;
  out->ping_sec = 20;  // GrpcStream.cs:41-43
  out->ping_wait_sec = 10;
  out->max_receive = 1 << 20;
  out->max_send = max_send;
  out->inbox_most = 256 << 10;
  return 1;
}

RoomLink* room_link_open(const char* url, const char* path, const char* session, size_t max_send) {
  return room_link_watched(url, path, session, max_send, NULL);
}

RoomLink* room_link_watched(const char* url, const char* path, const char* session, size_t max_send, const RoomLinkWatch* watch) {
  char host[256];
  GrpcLineOptions options;
  if (!room_line_options(url, max_send, host, sizeof host, &options)) return NULL;
  if (watch) options.work = watch->work, options.leaving = watch->leaving, options.arrived = watch->arrived, options.user = watch->user;
  RoomLink* link = (RoomLink*)calloc(1, sizeof *link);
  if (!link) return NULL;
  if ((link->line = grpc_line_open(&options)) && (link->stream = grpc_stream_open(link->line, path, session))) return link;
  room_link_close(link);
  return NULL;
}

void room_link_send(RoomLink* link, const void* message, size_t size) { grpc_send(link->line, link->stream, message, size, 0); }
int room_link_take(RoomLink* link, GrpcEvent* out) { return grpc_take(link->line, out); }

void room_link_close(RoomLink* link) {
  if (!link) return;
  grpc_line_close(link->line);
  free(link);
}
