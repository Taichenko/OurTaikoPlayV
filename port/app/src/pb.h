// Protocol Buffers' wire format, as much as the two protocols use: varints, doubles and bytes. Fields of the value 0
// are left out, as proto3 has it; a reader passes over what it does not know.
#ifndef PB_H
#define PB_H

#include <stdint.h>
#include <string.h>

typedef struct { uint8_t* data; size_t size, room; int full; } PbOut;
typedef struct { const uint8_t* at; const uint8_t* end; int bad; } PbIn;
typedef struct { uint32_t field; int wire; uint64_t number; PbIn bytes; } PbField;

static inline void pb_raw(PbOut* o, const void* data, size_t size) {
  if (o->full || o->room - o->size < size) { o->full = 1; return; }
  if (size) memcpy(o->data + o->size, data, size);
  o->size += size;
}
static inline void pb_varint(PbOut* o, uint64_t v) {
  uint8_t b[10];
  size_t n = 0;
  do b[n++] = (uint8_t)((v & 127) | (v > 127 ? 128 : 0)); while (v >>= 7);
  pb_raw(o, b, n);
}
static inline void pb_int(PbOut* o, uint32_t field, int64_t v) {  // also uint32, bool and enums
  if (v) pb_varint(o, field << 3), pb_varint(o, (uint64_t)v);
}
static inline void pb_fixed(PbOut* o, double v) {
  uint64_t bits;
  uint8_t b[8];
  memcpy(&bits, &v, 8);
  for (int i = 0; i < 8; ++i) b[i] = (uint8_t)(bits >> (8 * i));
  pb_raw(o, b, 8);
}
static inline void pb_double(PbOut* o, uint32_t field, double v) {
  uint64_t bits;
  memcpy(&bits, &v, 8);
  if (bits) pb_varint(o, field << 3 | 1), pb_fixed(o, v);
}
static inline void pb_bytes(PbOut* o, uint32_t field, const void* data, size_t size) {
  if (size) pb_varint(o, field << 3 | 2), pb_varint(o, size), pb_raw(o, data, size);
}
static inline void pb_text(PbOut* o, uint32_t field, const char* s) { pb_bytes(o, field, s, strlen(s)); }
// A message within: written behind 5 bytes kept for its length, and moved up to it. Present though it is empty.
static inline size_t pb_begin(PbOut* o, uint32_t field) {
  pb_varint(o, field << 3 | 2);
  const size_t at = o->size;
  pb_raw(o, "\0\0\0\0", 5);
  return at;
}
static inline void pb_end(PbOut* o, size_t at) {
  if (o->full) return;
  const size_t size = o->size - at - 5;
  o->size = at;
  pb_varint(o, size);
  memmove(o->data + o->size, o->data + at + 5, size);
  o->size += size;
}

static inline PbIn pb_in(const void* data, size_t size) { return (PbIn){(const uint8_t*)data, (const uint8_t*)data + size, 0}; }
static inline uint64_t pb_get(PbIn* in) {
  uint64_t v = 0;
  for (int shift = 0; shift < 64 && in->at < in->end; shift += 7) {
    const uint8_t b = *in->at++;
    v |= (uint64_t)(b & 127) << shift;
    if (b < 128) return v;
  }
  in->bad = 1;
  return 0;
}
static inline uint64_t pb_get_fixed(PbIn* in, int size) {
  uint64_t v = 0;
  if (in->end - in->at < size) return in->bad = 1, 0;
  for (int i = 0; i < size; ++i) v |= (uint64_t)*in->at++ << (8 * i);
  return v;
}
static inline int pb_next(PbIn* in, PbField* f) {  // 0 at the end, or where it is no message (in->bad)
  if (in->bad || in->at >= in->end) return 0;
  const uint64_t key = pb_get(in);
  f->field = (uint32_t)(key >> 3);
  f->wire = (int)(key & 7);
  f->number = 0;
  if (!f->field) return in->bad = 1, 0;
  if (f->wire == 0) f->number = pb_get(in);
  else if (f->wire == 1) f->number = pb_get_fixed(in, 8);
  else if (f->wire == 5) f->number = pb_get_fixed(in, 4);
  else if (f->wire == 2) {
    const uint64_t size = pb_get(in);
    if (in->bad || size > (uint64_t)(in->end - in->at)) return in->bad = 1, 0;
    f->bytes = pb_in(in->at, (size_t)size);
    in->at += size;
  } else in->bad = 1;
  return !in->bad;
}
static inline double pb_as_double(uint64_t bits) { double v; memcpy(&v, &bits, 8); return v; }

#endif  // PB_H
