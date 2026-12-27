// What the server of remote two-player play says, for the tests of remote_session.cpp and remote.cpp: written with pb.h,
// field by field, as proto/duo.proto numbers them.
#ifndef REMOTE_ROOMS_H
#define REMOTE_ROOMS_H

#include <string>
#include <vector>

#include "../src/remote_wire.h"
#include "wire_fields.h"

static Bytes packed(uint32_t number, const std::vector<int>& of) {
  uint8_t data[4096];
  PbOut o = {data, 0, sizeof data, 0};
  for (int v : of) pb_varint(&o, (uint64_t)(int64_t)v);
  return of.empty() ? Bytes() : field(number, Bytes((char*)data, o.size));
}

struct DuoSetup {
  std::string course = "Oni", side = "p1", hash = "hash";
  int block = 3, level = 8, speed = 15, inverse = 0, display = 0, random = 1;
  Bytes bytes() const {
    return field(1, course) + field(2, side) + field(3, block) + field(4, hash) + field(5, level) + field(6, speed) + field(7, inverse) + field(8, display) + field(9, random);
  }
};
struct DuoMember {
  int seat = 1;  // Seat: 1 or 2
  std::string id = "me", name = "Don";
  int connected = 1, ready = 0, prepared = 0, loaded = 0, finished = 0, left_play = 0, again = 0, has_setup = 0;
  Bytes setup;
  std::vector<int> flipped;
  Bytes bytes() const {
    return field(1, seat) + field(2, id) + field(3, name) + field(5, connected) + (has_setup ? field(6, setup) : Bytes()) + field(7, ready) + field(8, prepared) + packed(9, flipped) +
           field(10, loaded) + field(11, finished) + field(12, left_play) + field(13, again);
  }
};
struct DuoRoom {
  std::string code = "48213", match, source, chart, title = "Song", json;
  int phase = REMOTE_WAITING_ROOM, round = 1, chooser = 1, completed = 0, stage_seed = 0;
  int64_t left_ms = 0;
  std::vector<DuoMember> members = {DuoMember()};
  Bytes bytes() const {
    Bytes r = field(1, code) + field(2, phase) + field(3, round) + field(4, left_ms ? 1766620800000 + left_ms : 0) + field(5, (int64_t)1766620800000) + field(6, chooser);
    for (const DuoMember& m : members) r += field(7, m.bytes());
    if (!chart.empty()) r += field(8, field(1, source) + field(2, chart) + field(3, title) + field(5, json));
    return field(2, r + field(9, match) + field(10, completed) + field(11, stage_seed));
  }
};

static Bytes duo_welcome(int seat, const std::string& token, uint32_t acknowledged, const std::string& id = "me", int reconnect_ms = 15000) {
  return field(1, field(1, id) + field(2, seat) + (token.empty() ? Bytes() : field(3, token)) + field(4, 1) + field(5, (int64_t)acknowledged) + field(6, reconnect_ms));
}
static Bytes duo_start(int round, const std::string& match, double server_ms) { return field(3, field(1, round) + field(2, match) + field_of(3, server_ms)); }
static Bytes duo_batch(const std::string& match, uint32_t number, double progress_ms, const std::vector<OnlineInput>& strikes) {
  Bytes times, types;
  for (const OnlineInput& s : strikes) times.append((const char*)&s.ms, 8), types += (char)s.type;
  return field(4, field(1, match) + field(2, (int64_t)number) + (strikes.empty() ? Bytes() : field(3, times) + field(4, types)) + field_of(5, progress_ms));
}
static Bytes duo_ack(const std::string& match, uint32_t number) { return field(5, field(1, match) + field(2, (int64_t)number)); }
static Bytes duo_partner_finish(const std::string& match, uint32_t last, double final_ms, const Bytes& stats) {
  return field(6, field(1, match) + field(2, (int64_t)last) + field_of(3, final_ms) + field(4, stats));
}
static Bytes duo_finish_ack(const std::string& match) { return field(7, field(1, match)); }
static Bytes duo_pong(uint32_t id, double server_ms) { return field(8, field(1, (int64_t)id) + field_of(2, server_ms)); }
static Bytes duo_notice(const char* code, int seat = 0) { return field(9, field(1, code) + field(3, seat)); }
static Bytes duo_closed(const char* code) { return field(10, field(1, code)); }

#endif  // REMOTE_ROOMS_H
