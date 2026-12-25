// The room server of the tests that play the game's side with the real session and its thread: what it says is pushed,
// what it is told is read back.
#ifndef ROOM_DESK_H
#define ROOM_DESK_H

#include <unistd.h>

#include <atomic>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

#include "../src/grpc_line.h"
#include "../src/multi.h"
#include "multi_rooms.h"

struct Desk {  // shared with the room's thread
  std::mutex mutex;
  std::deque<Bytes> inbox;
  std::vector<Bytes> got;
  std::string ends, find_says, session_says;
  std::vector<Bytes> greeting;  // what a stream begins with
  std::atomic<int> opened{0}, open{0}, renewed{0};
  std::atomic<bool> hold{false}, mute{false}, dead{false};  // dead: nobody answers a new stream
  Bytes taken;
} desk;
static int s_account = 1;

static const MultiServices FAKE = {
    [](void*, char* url, size_t size, int* protocol) {
      while (desk.hold && !multi_giving_up()) usleep(500);
      snprintf(url, size, "http://room.test");
      *protocol = 2;
      return desk.find_says.c_str();
    },
    [](void*, int renew, char* session, size_t size) {
      desk.renewed += renew;
      snprintf(session, size, "s");
      return desk.session_says.c_str();
    },
    [](void*) { return (int)!multi_giving_up(); },
    [](void*, const char*, const char*) -> void* {
      for (int i = 0; desk.dead && i < 1000 && !multi_giving_up(); ++i) usleep(1000);
      std::lock_guard<std::mutex> lock(desk.mutex);
      desk.inbox.assign(desk.greeting.begin(), desk.greeting.end());
      desk.ends = desk.dead ? "SERVER_UNREACHABLE" : "";
      if (desk.dead) desk.inbox.clear();
      ++desk.open, ++desk.opened;
      return &desk;
    },
    [](void*, void*, const void* message, size_t size) {
      std::lock_guard<std::mutex> lock(desk.mutex);
      desk.got.emplace_back((const char*)message, size);
      if (kind_of(desk.got.back()) == MULTI_SAY_LEAVE && !desk.mute) desk.inbox.push_back(closed("LEFT"));
    },
    [](void*, void*, MultiHeard* out) {
      std::lock_guard<std::mutex> lock(desk.mutex);
      *out = {};
      out->at = grpc_now();
      if (!desk.inbox.empty()) {
        desk.taken = desk.inbox.front();
        desk.inbox.pop_front();
        out->data = (const uint8_t*)desk.taken.data();
        out->size = desk.taken.size();
        return 1;
      }
      if (desk.ends.empty()) return 0;
      out->ended = 1;
      snprintf(out->code, sizeof out->code, "%s", desk.ends.c_str());
      desk.ends.clear();
      return 1;
    },
    [](void*, void*) { --desk.open; },
    [](void*) { return grpc_now(); },
    [](void*, const char*) {},
    nullptr,
    [] { return s_account; }};

static void push(const Bytes& m) {
  std::lock_guard<std::mutex> lock(desk.mutex);
  desk.inbox.push_back(m);
}
static void cut(const char* code) {
  std::lock_guard<std::mutex> lock(desk.mutex);
  desk.ends = code;
}
static void greet(std::vector<Bytes> with) {
  std::lock_guard<std::mutex> lock(desk.mutex);
  desk.greeting = std::move(with);
}
static std::vector<Bytes> told() {
  std::lock_guard<std::mutex> lock(desk.mutex);
  std::vector<Bytes> out;
  out.swap(desk.got);
  return out;
}

static FakeRoom of(int members, const char* host = nullptr) {
  static const char* const NAMES[] = {"Don", "Katsu", "三郎", "Shiro", "Goro"};
  FakeRoom room;
  room.members.clear();
  for (int i = 0; i < members; ++i) room.members.push_back({i ? std::string(32, (char)('a' + i)) : ME, NAMES[i], i, ""});
  if (host) room.host = host;
  return room;
}

#endif  // ROOM_DESK_H
