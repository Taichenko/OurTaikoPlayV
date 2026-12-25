// What a room server says, for the tests of multi_session.cpp and multi.cpp: written with pb.h, field by field, and what
// it is told read back.
#ifndef MULTI_ROOMS_H
#define MULTI_ROOMS_H

#include <string>
#include <vector>

#include "../src/multi_wire.h"
#include "../src/pb.h"

typedef std::string Bytes;

static Bytes field(uint32_t number, const Bytes& v) {
  uint8_t head[16];
  PbOut o = {head, 0, sizeof head, 0};
  pb_varint(&o, number << 3 | 2), pb_varint(&o, v.size());
  return Bytes((char*)head, o.size) + v;
}
static Bytes field(uint32_t number, int64_t v) {
  uint8_t data[24];
  PbOut o = {data, 0, sizeof data, 0};
  pb_int(&o, number, v);
  return Bytes((char*)data, o.size);
}
static Bytes field(uint32_t number, const char* v) { return field(number, Bytes(v)); }
static Bytes field(uint32_t number, int v) { return field(number, (int64_t)v); }

static const std::string ME(32, 'a'), RIVAL(32, 'b'), CHART(32, 'c');

struct FakeMember {
  std::string id, name;
  int slot;
  Bytes more;
};
struct FakeRoom {
  std::string code = "48213", host = ME;
  int phase = MULTI_LOBBY, round = 0;
  int64_t left_ms = 0, clock_ms = 1766620800000;
  std::vector<FakeMember> members = {{ME, "Don", 0, ""}};
  Bytes more;  // from field 10 on
  Bytes bytes() const {
    Bytes r = field(1, code) + field(3, phase) + field(4, left_ms ? clock_ms + left_ms : 0) + field(5, clock_ms) + field(6, host);
    for (const FakeMember& m : members) r += field(7, field(1, m.id) + field(2, m.name) + field(4, m.slot) + field(5, 1) + m.more);
    return field(2, r + field(8, 5) + field(9, round) + more + field(13, 2));
  }
};
static Bytes welcome() { return field(1, field(1, ME) + field(2, "Don") + field(3, 2)); }
static Bytes start_play(int round) { return field(3, field(1, round)); }
static Bytes stamp(const std::string& who, int which) { return field(5, field(1, who) + field(2, which)); }
static Bytes notice(const char* code) { return field(7, field(1, code)); }
static Bytes closed(const char* code) { return field(8, field(1, code)); }
static Bytes status_of(const std::string& who, int score) { return field(1, field(1, who) + field(2, field(1, score)) + field(3, 1)); }

// A chart as its source's API describes it.
static std::string chart_json(const std::string& id) {
  return "{\"id\":\"" + id + "\",\"numberId\":7,\"title\":\"Room Song\",\"subtitle\":\"Together\",\"maker\":\"m\",\"titleTranslations\":{\"zh\":\"\\u623f\\u95f4\\u6b4c\"},"
         "\"subtitleTranslations\":{},\"bpm\":240,\"offset\":-1.5,\"demoStart\":3,\"audioHash\":\"" + std::string(64, 'a') + "\",\"categoryIds\":[],\"uploader\":{\"id\":1},"
         "\"difficulties\":[{\"id\":11,\"chartHash\":\"v2:" + std::string(64, 'e') + "\",\"course\":\"Normal\",\"side\":\"single\",\"level\":4,\"maker\":\"\",\"branching\":false},"
         "{\"id\":12,\"chartHash\":\"v2:" + std::string(64, 'f') + "\",\"course\":\"Oni\",\"side\":\"single\",\"level\":8,\"maker\":\"\",\"branching\":true}]}";
}
static Bytes song(const char* source, const std::string& id, const std::string& json) {
  return field(10, field(1, source) + field(2, id) + field(3, "Room Song") + field(5, field(1, "Normal") + field(2, 4)) + field(5, field(1, "Oni") + field(2, 8)) + field(6, json)) +
         field(11, RIVAL);
}
static Bytes result(int round) {
  return field(12, field(1, round) + field(2, 1500) + field(3, field(1, ME) + field(2, "Don") + field(3, "Oni") + field(6, 1) + field(7, 2)) + field(6, "Room Song"));
}

// The kind of what the game said, and the field `number` of it: a number's as text.
static int kind_of(const Bytes& m) {
  PbIn in = pb_in(m.data(), m.size());
  PbField f;
  return pb_next(&in, &f) ? (int)f.field : 0;
}
static std::string part_of(const Bytes& m, uint32_t number) {
  PbIn in = pb_in(m.data(), m.size());
  PbField f;
  if (!pb_next(&in, &f)) return "";
  in = f.bytes;
  while (pb_next(&in, &f))
    if (f.field == number) return f.wire == 2 ? std::string((const char*)f.bytes.at, (size_t)(f.bytes.end - f.bytes.at)) : std::to_string(f.number);
  return "-";
}

#endif  // MULTI_ROOMS_H
