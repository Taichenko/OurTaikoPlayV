// LiveConnection.cs with duo.proto's messages (RemoteMessages.cs) and RemoteClock.cs: the clock is asked from the line's
// own thread, which stamps what leaves and what arrives, whatever the game's thread is busy with.
#ifndef LIVE_H
#define LIVE_H

#include "grpc_line.h"

#include <stdatomic.h>

#define LIVE_TRIPS 32
#define LIVE_WAITING 64  // pings that were not answered yet: 6 s of silence end the line long before

typedef struct {
  // Set before the line opens.
  int stream;               // grpc_stream_open gives 1 first
  double silence_sec;       // 6
  // The line's thread alone.
  double trips[LIVE_TRIPS], offsets[LIVE_TRIPS];
  struct { uint32_t id; double at; } sent[LIVE_WAITING];
  int count, pings, answered, heard, heard_before;
  uint32_t last_id;
  double looked, asked, silent;
  // For any thread to read.
  atomic_int measured;      // trips so far; from 5 on the difference is used
  _Atomic(double) offset_ms, round_trip_ms;
} Live;

void live_make(Live* live, double silence_sec);
void live_work(void* user, GrpcLine* line, double now);
void live_leaving(void* user, int stream, const uint8_t* message, size_t size, double now);
int live_arrived(void* user, int stream, const uint8_t* message, size_t size, double now);
double live_to_local(const Live* live, double server_ms);  // RemoteClock.ToLocal

#endif  // LIVE_H
