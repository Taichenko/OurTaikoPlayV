// Who plays remote two-player play where nobody sits at the drum: remote_play_server_test and the bench's `remote`. They
// choose, get ready and ask for the next song as the screens would, and strike the notes of the own lane, not all of them
// and not all well.
#ifndef DUEL_PLAYER_H
#define DUEL_PLAYER_H

#include <stdio.h>
#include <string.h>

#include "../src/game.h"
#include "../src/remote.h"

typedef struct {
  const char* song;  // online_id of fanmade's
  int course, speed, inverse, display, random;
  int asked, ready;  // the room's rounds this was done in
} DuelPlayer;

// Every frame in which no song is loaded or played.
static void duel_room(DuelPlayer* p, const RemoteState* s) {
  if (s->status != REMOTE_CONNECTED) return;
  const RemoteMember* const me = remote_me(s);
  if (s->room.phase == REMOTE_SELECT && remote_is_chooser(s) && !s->picking && p->asked != s->room.round) {
    static OtpvSongEntry song;
    song.server = 1;
    snprintf(song.online_id, sizeof song.online_id, "%s", p->song);
    if (remote_pick_song(&song)) p->asked = s->room.round;
  } else if (s->room.phase == REMOTE_SETUP && p->ready != s->room.round) {
    RemoteSetup setup;
    if (remote_setup_for(s, s->blocks, s->block_count, p->course, p->speed, p->inverse, p->display, p->random, &setup) && remote_set_setup(&setup, 1))
      p->ready = s->room.round;
  } else if (s->room.phase == REMOTE_RESULT && me && !me->again) {
    remote_again(1);
  }
}

// The buttons of this frame: every note is struck up to 60 ms before or after its time, by its number and `seed`; one in
// ten not at all and one in fifteen with the other face; rolls, balloons and mines every third frame.
static uint32_t duel_strikes(const OtpvGame* g, unsigned seed) {
  static int struck[4096], frames;
  static double before;
  const OtpvSeat* const seat = &g->seats[0];
  if (g->song_ms < before) memset(struck, 0, sizeof struck);
  before = g->song_ms;
  ++frames;
  if (!g->song_running) return 0;
  for (int i = 0; i < seat->chart.note_count && i < 4096; ++i) {
    const OtpvNote* const n = &seat->chart.notes[i];
    if (struck[i] || n->state) continue;
    const unsigned luck = ((unsigned)n->number * 2654435761u ^ seed * 40503u) >> 7;
    const int head = n->kind >= OTPV_NOTE_DON && n->kind <= OTPV_NOTE_BIG_KA;
    if (n->time_ms + (head ? (int)(luck % 121) - 60 : 0) > g->song_ms) continue;
    if (!head) {
      if (n->end_ms > g->song_ms && frames % 3 == 0) return (uint32_t)g->settings.keys[frames & 1 ? KEY_LEFT_DON : KEY_RIGHT_DON];
      continue;
    }
    struck[i] = 1;
    if (n->time_ms < g->song_ms - 200 || luck / 128 % 10 == 0) continue;
    const int is_ka = (n->kind == OTPV_NOTE_KA || n->kind == OTPV_NOTE_BIG_KA) != (luck / 2048 % 15 == 0);
    return (uint32_t)g->settings.keys[is_ka ? (i & 1 ? KEY_LEFT_KA : KEY_RIGHT_KA) : i & 1 ? KEY_LEFT_DON : KEY_RIGHT_DON];
  }
  return 0;
}

#endif  // DUEL_PLAYER_H
