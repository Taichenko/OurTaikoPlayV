#include "gpu_heap.h"

#include <stdlib.h>

#define ALIGN 256u          // more than GXM asks of a texture (16)
#define SMALL (64u * 1024)  // these are kept together at a block's end, so as not to break up the rest
#define BLOCKS 16

struct GpuPiece {
  GpuPiece *before, *after;  // its neighbours in memory
  uint8_t* at;
  uint32_t size;
  uint8_t used, block;
};

static struct { GpuPiece* first; uint8_t* base; uint32_t size, used; } g_blocks[BLOCKS];
static int g_count;

int gpu_heap_add(void* base, uint32_t size) {
  GpuPiece* p = g_count < BLOCKS ? (GpuPiece*)calloc(1, sizeof *p) : NULL;
  if (!p) return 0;
  p->at = (uint8_t*)base;
  p->size = size & ~(ALIGN - 1);
  p->block = (uint8_t)g_count;
  g_blocks[g_count].first = p;
  g_blocks[g_count].base = p->at;
  g_blocks[g_count].size = p->size;
  g_blocks[g_count++].used = 0;
  return 1;
}

GpuPiece* gpu_heap_take(uint32_t size) {
  size = (size + ALIGN - 1) & ~(ALIGN - 1);
  if (!size) return NULL;
  for (int b = 0; b < g_count; ++b) {
    if (g_blocks[b].size - g_blocks[b].used < size) continue;
    GpuPiece* best = NULL;  // the tightest; of small ones the last such
    for (GpuPiece* p = g_blocks[b].first; p; p = p->after)
      if (!p->used && p->size >= size && (!best || p->size < best->size || (size <= SMALL && p->size == best->size))) best = p;
    if (!best) continue;
    if (best->size > size) {
      GpuPiece* rest = (GpuPiece*)calloc(1, sizeof *rest);
      if (!rest) return NULL;
      // `low` and `high` are its two parts; a small one takes the upper.
      GpuPiece *low = best, *high = rest;
      const uint32_t cut = size <= SMALL ? best->size - size : size;
      *high = (GpuPiece){low, low->after, low->at + cut, low->size - cut, 0, (uint8_t)b};
      if (low->after) low->after->before = high;
      low->after = high;
      low->size = cut;
      best = size <= SMALL ? high : low;
    }
    best->used = 1;
    g_blocks[b].used += best->size;
    return best;
  }
  return NULL;
}

void* gpu_heap_at(const GpuPiece* p) { return p->at; }

static void join(GpuPiece* p) {  // with the one after it
  GpuPiece* q = p->after;
  p->size += q->size;
  p->after = q->after;
  if (q->after) q->after->before = p;
  free(q);
}

void gpu_heap_give(GpuPiece* p) {
  if (!p) return;
  p->used = 0;
  g_blocks[p->block].used -= p->size;
  if (p->after && !p->after->used) join(p);
  if (p->before && !p->before->used) join(p->before);
}

void* gpu_heap_drop(void) {
  if (g_count < 2 || g_blocks[g_count - 1].used) return NULL;
  free(g_blocks[--g_count].first);
  return g_blocks[g_count].base;
}

uint32_t gpu_heap_used(void) {
  uint32_t n = 0;
  for (int b = 0; b < g_count; ++b) n += g_blocks[b].used;
  return n;
}

uint32_t gpu_heap_size(void) {
  uint32_t n = 0;
  for (int b = 0; b < g_count; ++b) n += g_blocks[b].size;
  return n;
}

uint32_t gpu_heap_largest(void) {
  uint32_t n = 0;
  for (int b = 0; b < g_count; ++b)
    for (const GpuPiece* p = g_blocks[b].first; p; p = p->after)
      if (!p->used && p->size > n) n = p->size;
  return n;
}

void gpu_heap_forget(void) {
  while (g_count) {
    for (GpuPiece *p = g_blocks[--g_count].first, *next; p; p = next) {
      next = p->after;
      free(p);
    }
    g_blocks[g_count].first = NULL;
  }
}
