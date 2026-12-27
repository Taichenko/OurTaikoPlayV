// The drums of a song of remote_server_test and of the bench's `duel`: made up from the match, so that either side knows
// both and can tell whether a strike of the other's is the right one.
#ifndef DUEL_DRUM_H
#define DUEL_DRUM_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "../src/online.h"

typedef struct { OnlineInput all[512]; int count; double final_ms; } DuelDrum;

static double duel_chance(uint64_t* seed) { return *seed = *seed * 6364136223846793005ull + 1442695040888963407ull, (double)(*seed >> 33) / 2147483648.0; }
static void duel_drum(DuelDrum* d, const char* match, int seat) {
  char head[16] = "";
  strncpy(head, match, 15);
  uint64_t seed = strtoull(head, NULL, 16) * 2 + (unsigned)seat;
  d->count = 0;
  for (double ms = 100 + duel_chance(&seed) * 500; ms < 6000 && d->count < 512;) {
    d->all[d->count].ms = ms;
    d->all[d->count++].type = (int)(duel_chance(&seed) * 4);
    ms += duel_chance(&seed) < 0.1 ? duel_chance(&seed) * 2 : 15 + duel_chance(&seed) * 150;
  }
  d->final_ms = 6000 + duel_chance(&seed) * 500;
}
static int duel_same(const DuelDrum* d, int i, double ms, int is_ka, int is_right) {
  return i < d->count && ms == d->all[i].ms && is_ka == (d->all[i].type == 0 || d->all[i].type == 3) && is_right == (d->all[i].type >= 2);
}

#endif  // DUEL_DRUM_H
