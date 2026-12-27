#include "stage_pack.h"

#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "png_half.h"

#define PIECE (32u * 1024u)

struct StagePacker {
  int (*write)(void*, const void*, size_t);
  void* user;
  uint8_t head[8];
  int have, started, failed;
  enum { AT_CHUNK, AT_COPY, AT_PICTURE } at;
  uint32_t left;
  PngHalf* png;
  z_stream z;
  int packing, w, pictures;
  uint8_t piece[PIECE];  // what the deflater made
};

static void put32(uint8_t* to, uint32_t v) {
  for (int k = 0; k < 4; ++k) to[k] = (uint8_t)(v >> (8 * k));
}

static int put(StagePacker* p, const void* data, size_t n) { return p->write(p->user, data, n); }

static int put_piece(StagePacker* p) {
  const uint32_t n = PIECE - p->z.avail_out;
  uint8_t head[8] = {'T', 'E', 'X', 'D'};
  put32(head + 4, n);
  p->z.next_out = p->piece;
  p->z.avail_out = PIECE;
  return !n || (put(p, head, 8) && put(p, p->piece, n));
}

static int picture_begins(void* user, int w, int h, float ends_x, float ends_y) {
  StagePacker* p = (StagePacker*)user;
  uint8_t head[24] = {'T', 'E', 'X', 'H', 16};
  put32(head + 8, (uint32_t)w);
  put32(head + 12, (uint32_t)h);
  uint32_t bits;
  memcpy(&bits, &ends_x, 4);
  put32(head + 16, bits);
  memcpy(&bits, &ends_y, 4);
  put32(head + 20, bits);
  // Filtering the rows as a PNG does makes the file no smaller, and the quickest level makes it a tenth larger than the
  // usual one in a third of the time.
  if (deflateInit2(&p->z, 1, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) != Z_OK) return 0;
  p->packing = 1;
  p->w = w;
  p->z.next_out = p->piece;
  p->z.avail_out = PIECE;
  return put(p, head, sizeof head);
}

static int picture_row(void* user, const uint32_t* px) {
  StagePacker* p = (StagePacker*)user;
  p->z.next_in = (Bytef*)px;
  p->z.avail_in = (uInt)p->w * 4;
  while (p->z.avail_in) {
    if (deflate(&p->z, Z_NO_FLUSH) != Z_OK) return 0;
    if (!p->z.avail_out && !put_piece(p)) return 0;
  }
  return 1;
}

static int picture_ends(StagePacker* p) {
  if (!p->packing || !png_half_whole(p->png)) return 0;
  for (int rc = Z_OK; rc != Z_STREAM_END;) {
    rc = deflate(&p->z, Z_FINISH);
    if ((rc != Z_OK && rc != Z_STREAM_END && rc != Z_BUF_ERROR) || !put_piece(p)) return 0;
  }
  return 1;
}

StagePacker* stage_packer_new(int (*write)(void*, const void*, size_t), void* user) {
  StagePacker* p = (StagePacker*)calloc(1, sizeof *p);
  if (!p) return NULL;
  p->write = write;
  p->user = user;
  return p;
}

void stage_packer_free(StagePacker* p) {
  if (!p) return;
  if (p->packing) deflateEnd(&p->z);
  png_half_free(p->png);
  free(p);
}

static int feed(StagePacker* p, const uint8_t* from, size_t n) {
  while (n) {
    if (p->at == AT_CHUNK) {
      size_t some = (size_t)(8 - p->have);
      if (some > n) some = n;
      memcpy(p->head + p->have, from, some);
      from += some;
      n -= some;
      p->have += (int)some;
      if (p->have < 8) return 1;
      p->have = 0;
      if (!p->started) {  // "OTAN", a version, flags
        if (memcmp(p->head, "OTAN", 4) != 0 || !put(p, p->head, 8)) return 0;
        p->started = 1;
        continue;
      }
      p->left = (uint32_t)p->head[4] | (uint32_t)p->head[5] << 8 | (uint32_t)p->head[6] << 16 | (uint32_t)p->head[7] << 24;
      if (!memcmp(p->head, "TEXR", 4)) {
        const PngHalfSink sink = {picture_begins, picture_row, p};
        if (p->pictures++ || !(p->png = png_half_new(STAGE_PICTURE_MOST, &sink))) return 0;
        p->at = AT_PICTURE;
      } else {
        if (!memcmp(p->head, "TEX", 3) || !put(p, p->head, 8)) return 0;  // it is packed already
        p->at = p->left ? AT_COPY : AT_CHUNK;
      }
      continue;
    }
    const size_t some = p->left < n ? p->left : n;
    if (!(p->at == AT_COPY ? put(p, from, some) : png_half_feed(p->png, from, some))) return 0;
    from += some;
    n -= some;
    p->left -= (uint32_t)some;
    if (!p->left && p->at == AT_PICTURE && !picture_ends(p)) return 0;
    if (!p->left) p->at = AT_CHUNK;
  }
  return 1;
}

int stage_packer_feed(StagePacker* p, const void* data, size_t n) {
  if (!p->failed && !feed(p, (const uint8_t*)data, n)) p->failed = 1;
  return !p->failed;
}

int stage_packer_end(StagePacker* p) { return !p->failed && p->started && p->pictures == 1 && p->at == AT_CHUNK && !p->have; }
