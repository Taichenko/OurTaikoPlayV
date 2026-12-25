#include "kusudama.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MATCH_MS 100.0   // Kusudama.MatchWindow
#define MOJI_BALLOON 9   // NoteMoji.Balloon

void balls_free(KusudamaBalls* b) {
  free(b->members);
  free(b->balls);
  memset(b, 0, sizeof *b);
}

static int kusudamas(const OtpvLoadedChart* c) {
  int n = 0;
  for (int i = 0; i < c->note_count; ++i) n += c->notes[i].kind == OTPV_NOTE_KUSUDAMA;
  return n;
}

static void be_balloon(OtpvNote* n) {
  n->kind = OTPV_NOTE_BALLOON;
  n->moji = MOJI_BALLOON;
}

void balls_share(KusudamaBalls* b, OtpvLoadedChart* const charts[2]) {
  balls_free(b);
  const int most = kusudamas(charts[0]) + kusudamas(charts[1]);
  if (!most) return;
  BallMember* const all = (BallMember*)malloc(sizeof *all * (size_t)most);
  int* const at = (int*)malloc(sizeof *at * (size_t)most);  // which ball each is of
  b->members = (BallMember*)malloc(sizeof *b->members * (size_t)most);
  b->balls = (KusudamaBall*)calloc((size_t)most, sizeof *b->balls);
  if (!all || !at || !b->members || !b->balls) {
    free(all);
    free(at);
    balls_free(b);
    for (int seat = 0; seat < 2; ++seat)  // no memory: none has a partner
      for (int i = 0; i < charts[seat]->note_count; ++i)
        if (charts[seat]->notes[i].kind == OTPV_NOTE_KUSUDAMA) be_balloon(&charts[seat]->notes[i]);
    return;
  }
  // In order of time, the first seat's before the second's.
  int n = 0;
  for (int seat = 0; seat < 2; ++seat)
    for (int i = 0; i < charts[seat]->note_count; ++i) {
      if (charts[seat]->notes[i].kind != OTPV_NOTE_KUSUDAMA) continue;
      int to = n++;
      for (; to > 0 && charts[all[to - 1].seat]->notes[all[to - 1].note].time_ms > charts[seat]->notes[i].time_ms; --to) all[to] = all[to - 1];
      all[to] = (BallMember){seat, i};
    }
  // Each goes to the first ball whose own first note begins and ends when it does.
  BallMember* const lead = b->members;  // until the members are laid out
  int balls = 0;
  for (int i = 0; i < n; ++i) {
    const OtpvNote* const note = &charts[all[i].seat]->notes[all[i].note];
    int of = 0;
    for (; of < balls; ++of) {
      const OtpvNote* const first = &charts[lead[of].seat]->notes[lead[of].note];
      if (fabs(first->time_ms - note->time_ms) < MATCH_MS && fabs(first->end_ms - note->end_ms) < MATCH_MS) break;
    }
    if (of == balls) lead[balls++] = all[i];
    at[i] = of;
  }
  int laid = 0;
  for (int of = 0; of < balls; ++of) {
    int first = -1, shared = 0;
    for (int i = 0; i < n; ++i) {
      if (at[i] != of) continue;
      if (first < 0) first = all[i].seat;
      shared |= all[i].seat != first;
    }
    KusudamaBall* const ball = &b->balls[b->count];
    ball->from = laid;
    for (int i = 0; i < n; ++i) {
      if (at[i] != of) continue;
      if (shared) {
        b->members[laid++] = all[i];
        ++ball->count;
      } else {
        be_balloon(&charts[all[i].seat]->notes[all[i].note]);
      }
    }
    b->count += shared;
  }
  free(all);
  free(at);
}

int ball_of(const KusudamaBalls* b, int seat, int note) {
  for (int i = 0; i < b->count; ++i)
    for (int m = b->balls[i].from; m < b->balls[i].from + b->balls[i].count; ++m)
      if (b->members[m].seat == seat && b->members[m].note == note) return i;
  return -1;
}
