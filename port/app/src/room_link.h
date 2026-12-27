// One stream of a room server on a connection of its own (GrpcStream.cs): MultiTransport's, and what RemoteTransport's
// is opened with.
#ifndef OTPV_ROOM_LINK_H
#define OTPV_ROOM_LINK_H

#include "grpc_line.h"

#ifdef __cplusplus
extern "C" {
#endif

// The host of an address as the site gives one, "https://host" or "https://host:port". 0 for any other: without TLS
// only this machine is spoken to, as the session goes along.
int room_address(const char* url, char* host, size_t size, int* port, int* tls);
// The connection upstream makes there (GrpcLine). `host` is kept by the caller until grpc_line_open; `max_send` is 64 KB
// for マルチ演奏, 512 KB for remote play. 0 for an address that is none.
int room_line_options(const char* url, size_t max_send, char* host, size_t size, GrpcLineOptions* out);

// What the servers' certificates are checked by: net_trusted, and a test's own.
extern struct x509_store_st* (*room_certificates)(void);

typedef struct RoomLink RoomLink;
// `path`: "/ourtaiko.multiplay.v1.MultiEnso/Connect". NULL when it cannot; else it ends in one event with `ended`.
RoomLink* room_link_open(const char* url, const char* path, const char* session, size_t max_send);
typedef struct {  // GrpcLineOptions's, all on the line's thread
  void (*work)(void* user, GrpcLine* line, double now);
  void (*leaving)(void* user, int stream, const uint8_t* message, size_t size, double now);
  int (*arrived)(void* user, int stream, const uint8_t* message, size_t size, double now);
  void* user;
} RoomLinkWatch;
RoomLink* room_link_watched(const char* url, const char* path, const char* session, size_t max_send, const RoomLinkWatch* watch);  // NULL: nobody watches
void room_link_send(RoomLink* link, const void* message, size_t size);
int room_link_take(RoomLink* link, GrpcEvent* out);
void room_link_close(RoomLink* link);  // waits for its thread, a few ms; what was sent before still goes

#ifdef __cplusplus
}
#endif

#endif  // OTPV_ROOM_LINK_H
