// Messages of the room servers for the tests, written with pb.h field by field, and what the game said read back.
#ifndef WIRE_FIELDS_H
#define WIRE_FIELDS_H

#include <memory>
#include <string>
#include <vector>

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
static Bytes field_of(uint32_t number, double v) {
  uint8_t data[24];
  PbOut o = {data, 0, sizeof data, 0};
  pb_double(&o, number, v);
  return Bytes((char*)data, o.size);
}
static Bytes field(uint32_t number, const char* v) { return field(number, Bytes(v)); }
static Bytes field(uint32_t number, int v) { return field(number, (int64_t)v); }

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

// All of a message, or of one within it.
struct Fields {
  std::shared_ptr<const Bytes> data;  // copies share it, as the fields point into it
  std::vector<PbField> all;
  explicit Fields(const Bytes& m = Bytes()) : data(std::make_shared<const Bytes>(m)) {
    PbIn in = pb_in(data->data(), data->size());
    for (PbField f; pb_next(&in, &f);) all.push_back(f);
  }
  const PbField* at(uint32_t number) const {
    for (const PbField& f : all)
      if (f.field == number) return &f;
    return nullptr;
  }
  bool has(uint32_t number) const { return at(number) != nullptr; }
  int64_t whole(uint32_t number) const { return at(number) ? (int64_t)at(number)->number : 0; }
  double real(uint32_t number) const { return at(number) ? pb_as_double(at(number)->number) : 0; }
  Bytes text(uint32_t number) const {
    const PbField* f = at(number);
    return f && f->wire == 2 ? Bytes((const char*)f->bytes.at, (size_t)(f->bytes.end - f->bytes.at)) : "";
  }
  Fields part(uint32_t number) const { return Fields(text(number)); }
  std::vector<double> reals(uint32_t number) const {
    std::vector<double> out;
    const Bytes packed = text(number);
    for (size_t i = 0; i + 8 <= packed.size(); i += 8) out.push_back(0), memcpy(&out.back(), &packed[i], 8);
    return out;
  }
};

#endif  // WIRE_FIELDS_H
