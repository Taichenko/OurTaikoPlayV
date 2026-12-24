// The textures' memory: pieces do not overlap, and what is given back is whole again. Then the play screen's
// load, in a random order many times over, has to fit into the console's video memory.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/gpu_heap.h"

#define MB (1024u * 1024)

int main(void) {
  enum { N = 400 };
  static uint8_t room[4 * MB], more[MB];
  static GpuPiece* p[N];
  static uint32_t size[N];
  assert(!gpu_heap_take(1));
  assert(gpu_heap_add(room, sizeof room) && gpu_heap_add(more, sizeof more));
  assert(gpu_heap_largest() == 4 * MB && !gpu_heap_take(4 * MB + 1) && !gpu_heap_take(0));
  srand(1);
  int refused = 0;
  for (int round = 0; round < 200000; ++round) {
    const int i = rand() % N;
    if (p[i]) {
      const uint8_t* at = gpu_heap_at(p[i]);
      for (uint32_t k = 0; k < size[i]; k += 97) assert(at[k] == (uint8_t)i);
      assert(at[size[i] - 1] == (uint8_t)i);
      gpu_heap_give(p[i]);
      p[i] = NULL;
      continue;
    }
    size[i] = 1 + (uint32_t)rand() % (rand() % 8 ? 9000 : 200000);
    p[i] = gpu_heap_take(size[i]);
    if (!p[i]) { ++refused; continue; }
    assert(((uintptr_t)gpu_heap_at(p[i]) - (uintptr_t)room) % 256 == 0 || (uint8_t*)gpu_heap_at(p[i]) >= more);
    memset(gpu_heap_at(p[i]), i, size[i]);
  }
  for (int i = 0; i < N; ++i) gpu_heap_give(p[i]), p[i] = NULL;
  assert(gpu_heap_used() == 0 && gpu_heap_largest() == 4 * MB && gpu_heap_size() == 5 * MB);
  assert(gpu_heap_drop() == more && !gpu_heap_drop());
  gpu_heap_forget();
  assert(!gpu_heap_size());

  // 70 MB of the wheel's pictures and 85 of the play screen's, one after the other, in 96 MB. The base is
  // never written to.
  assert(gpu_heap_add((void*)(uintptr_t)0x60000000, 96 * MB));
  uint32_t most = 0;
  for (int round = 0; round < 300; ++round) {
    const uint32_t want = round & 1 ? 85 * MB : 70 * MB;
    uint32_t sum = 0;
    int n = 0;
    while (n < N && sum < want) {
      uint32_t s = rand() % 4 ? 2000 + (uint32_t)rand() % 300000 : 1 * MB + (uint32_t)rand() % MB;
      if (sum + s > want) s = want - sum;
      p[n] = gpu_heap_take(s);
      assert(p[n]);
      sum += s;
      ++n;
    }
    if (gpu_heap_used() > most) most = gpu_heap_used();
    while (n) {  // in any order
      const int i = rand() % n;
      gpu_heap_give(p[i]);
      p[i] = p[--n];
      p[n] = NULL;
    }
  }
  assert(gpu_heap_used() == 0 && gpu_heap_largest() == 96 * MB);
  printf("gpu_heap: OK (%d refused in a full one, at most %.1f MB of 96)\n", refused, (double)most / MB);
  return 0;
}
