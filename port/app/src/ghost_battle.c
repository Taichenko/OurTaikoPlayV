#include "ghost_battle.h"

#include <stdio.h>

#include "game_parts.h"
#include "lang.h"
#include "replay.h"
#include "second_seat.h"

static struct {
  SecondSeat seat;
  GhostMatch* match;  // NULL: no battle
  ReplayFeed feed;
  OtpvGame* game;
  int course_before;  // on the course screen, which seats[0].sel_course is of
} s;

static const char* ghost_name(void) { return s.match->nickname[0] ? s.match->nickname : tr("幽灵"); }

// GhostMode.Options and .Chart: both lanes have the recording's, and the player their own drum.
static int prepare(void* of, OtpvSeat* seat, int second) {
  (void)of;
  const Replay* const record = s.match->record;
  seat->auto_play = 0;
  seat->opt_speed = record->speed;
  seat->opt_inverse = record->inverse;
  seat->opt_display = record->display;
  seat->opt_random = record->random;
  if (second) seat->opt_neiro = NEIRO_MUTE;
  replay_apply(record, &seat->chart);
  return 1;
}

static void begin(void* of, OtpvGame* g, OtpvSeat* seat) {
  (void)of;
  (void)g;
  s.feed = replay_feed(s.match->record, &seat->chart);
}

static void play(void* of, OtpvGame* g, OtpvSeat* seat) {
  (void)of;
  double at;
  int is_ka, is_right;
  while (replay_take(&s.feed, g->song_ms, &at, &is_ka, &is_right)) strike_at(g, seat, at, is_ka, is_right, 0);
  advance_to(g, seat, g->song_ms, 0);
}

static GhostSide side_of(const OtpvSeat* seat, int level) {
  return (GhostSide){.score = seat->score, .good = seat->good, .ok = seat->ok, .bad = seat->bad, .max_combo = seat->max_combo,
                     .rolls = seat->rolls, .crown = seat->res_crown, .course = seat->chart.course_id, .level = level};
}

// GhostSelectScene.TakeOutcome
static void seen(void* of, OtpvGame* g) {
  (void)of;
  const int level = (int)s.match->song.courses[s.seat.course].level;
  GhostOutcome o = {.player = side_of(&g->seats[0], level), .ghost = side_of(&g->seats[1], level)};
  snprintf(o.title, sizeof o.title, "%s", s.match->song.title);
  snprintf(o.player_name, sizeof o.player_name, "%s", g->player_name[0] ? g->player_name : "Don-chan");
  snprintf(o.ghost_name, sizeof o.ghost_name, "%s", ghost_name());
  ghost_select_show(&o);
}

static void leave(void* of) {
  (void)of;
  OtpvSeat* const seat = &s.game->seats[0];
  seat->sel_course = s.course_before;
  reset_options(s.game, seat);
  ghost_match_free(s.match);
  s.match = NULL;
}

int ghost_battle(OtpvGame* g, GhostMatch* match) {
  int slot = 0;
  while (slot < match->song.num_courses && match->song.courses[slot].course_id != match->course) ++slot;
  if (!match->record || slot == match->song.num_courses) return 0;
  play_with(g, NULL);
  s.match = match;
  s.game = g;
  s.course_before = g->seats[0].sel_course;
  s.seat = (SecondSeat){.name = ghost_name(), .song = &match->song, .course = slot, .side = match->side, .own_side = match->side,
                        .shares = 1, .timing = 1, .both = 1, .activity = "ghost", .back = OTPV_SCREEN_GHOST_SELECT,
                        .prepare = prepare, .begin = begin, .play = play, .seen = seen, .leave = leave};
  g->seats[0].sel_course = slot;
  play_with(g, &s.seat);
  loading_from_ghost(g);
  return 1;
}
