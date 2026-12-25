// One HTTP/2 connection to a gRPC server and the streams on it: upstream's GrpcLine and GrpcStream (GrpcStream.cs) on
// nghttp2 and OpenSSL. One thread does everything that can wait: the name, the connection, TLS, reading and writing.
// The game's thread gives and takes messages over two queues without a lock. Nothing of it is there before a line is
// opened or after it is closed. Every line is closed before net_stop.
#ifndef GRPC_LINE_H
#define GRPC_LINE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GRPC_STREAMS 4  // at once on a line; world mode has three

enum {
  GRPC_OK = 0, GRPC_CANCELLED = 1, GRPC_UNKNOWN = 2, GRPC_DEADLINE_EXCEEDED = 4, GRPC_PERMISSION_DENIED = 7,
  GRPC_RESOURCE_EXHAUSTED = 8, GRPC_FAILED_PRECONDITION = 9, GRPC_UNIMPLEMENTED = 12, GRPC_INTERNAL = 13,
  GRPC_UNAVAILABLE = 14, GRPC_UNAUTHENTICATED = 16
};

typedef struct GrpcLine GrpcLine;

typedef struct {
  const char* host;
  int port;
  // What a server's certificate is checked against, asked for on the line's thread and not given away: net_trusted
  // (net.h). NULL: HTTP/2 without TLS, for a server on this machine.
  struct x509_store_st* (*certificates)(void);
  const char* user_agent;
  double connect_sec;     // for the name, and again for the connection and TLS together
  double ping_sec, ping_wait_sec;  // HTTP/2's own keep-alive (Http2KeepAliveInterval and -Timeout: 20 and 10)
  size_t max_receive;     // of one message (MaxReceiveMessageSize: 1 MB)
  size_t max_send;        // of one message (MaxSendMessageSize: 64 KB; RemoteTransport.MaxSendBytes: 512 KB)
  size_t inbox_most;      // bytes nobody has taken yet, over which the server is given no more window

  // On the line's own thread; each may be NULL.
  void (*work)(void* user, GrpcLine* line, double now);  // every few ms
  void (*leaving)(void* user, int stream, const uint8_t* message, size_t size, double now);  // as its first byte is written
  int (*arrived)(void* user, int stream, const uint8_t* message, size_t size, double now);   // 1: nobody else need see it
  void* user;
} GrpcLineOptions;

typedef struct {
  int stream;
  int ended;             // the stream is over, with `status` and `detail`; else a message
  int status;
  char detail[96];
  const uint8_t* data;   // until the next grpc_take
  size_t size;
  double at;             // when it arrived, by grpc_now
} GrpcEvent;

typedef struct {
  size_t h2_bytes, h2_most;    // what nghttp2 holds, and the most it held
  size_t inbox_bytes, inbox_most;
  int turns;                   // of the thread's loop
  char tls[48];                // version and cipher
} GrpcLineStats;

double grpc_now(void);  // seconds, the clock of every time here

// ---- the game's thread ----
GrpcLine* grpc_line_open(const GrpcLineOptions* options);  // the thread starts here; NULL when it cannot
void grpc_line_close(GrpcLine* line);                      // closes the streams, waits for the thread
// The same without waiting, after which no stream is opened: once it has ended, grpc_line_close does not wait.
void grpc_line_end(GrpcLine* line);
int grpc_line_ended(const GrpcLine* line);
// Its number, never used twice; 0: no memory. However it goes, it comes to one event with `ended`.
int grpc_stream_open(GrpcLine* line, const char* path, const char* bearer);
void grpc_send(GrpcLine* line, int stream, const void* message, size_t size, int last);  // `last`: nothing follows
void grpc_stream_close(GrpcLine* line, int stream);        // ends it with GRPC_CANCELLED
int grpc_take(GrpcLine* line, GrpcEvent* out);
void grpc_line_stats(const GrpcLine* line, GrpcLineStats* out);

// ---- the line's thread, from `work` and `arrived` ----
void grpc_send_here(GrpcLine* line, int stream, const void* message, size_t size);
void grpc_lose_here(GrpcLine* line, const char* why);      // the line is dead whatever the socket says

const char* grpc_code_of(int status, const char* detail);  // GrpcStream.CodeOf; RemoteTransport has one more

#ifdef __cplusplus
}
#endif

#endif  // GRPC_LINE_H
