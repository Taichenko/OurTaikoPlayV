// The host preview has no gRPC: a room of its is a test's (multi_use), and any other cannot be reached.
#include <time.h>

#include "room_link.h"

double grpc_now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}
const char* grpc_code_of(int status, const char* detail) { return (void)status, (void)detail, "CONNECTION_LOST"; }

RoomLink* room_link_open(const char* url, const char* path, const char* session, size_t max_send) {
  return room_link_watched(url, path, session, max_send, NULL);
}
RoomLink* room_link_watched(const char* url, const char* path, const char* session, size_t max_send, const RoomLinkWatch* watch) {
  return (void)url, (void)path, (void)session, (void)max_send, (void)watch, NULL;
}
void room_link_send(RoomLink* link, const void* message, size_t size) { (void)link, (void)message, (void)size; }
int room_link_take(RoomLink* link, GrpcEvent* out) { return (void)link, (void)out, 0; }
void room_link_close(RoomLink* link) { (void)link; }
void grpc_send_here(GrpcLine* line, int stream, const void* message, size_t size) { (void)line, (void)stream, (void)message, (void)size; }
void grpc_lose_here(GrpcLine* line, const char* why) { (void)line, (void)why; }
