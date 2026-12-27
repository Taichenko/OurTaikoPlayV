#include "remote_play.h"

#ifdef OTPV_ROOMS

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "curtain.h"
#include "draw.h"
#include "game_parts.h"
#include "grpc_line.h"
#include "log_vita.h"
#include "pictures.h"
#include "remote_charts.h"
#include "remote_outcome.h"
#include "replay.h"
#include "room_parts.h"
#include "second_seat.h"
#include "settings.h"
#include "skin.h"
#include "song_ahead.h"

#define LEAVE_CONFIRM_SEC 3  // RemoteMode.LeaveConfirmSeconds
#define PARTNER_FADE 140     // RemotePairMode.DefaultFade

static struct {
  SecondSeat seat;
  const RemoteState* now;  // remote_look's of this frame
  int launched;            // the last round that was, of this session
  int round;               // the one that is on, 0 for none
  int own;                 // the player's place in the room
  OtpvSongEntry song;      // the room's own copy goes with the next room it hears of
  RemoteSeat seats[2];     // by place
  char match[REMOTE_ID];
  struct { int speed, inverse, display, random, course; } kept;  // what the player had set before

  // The loading. `turned` has the player's chart first, then the partner's.
  Replay turned[2];        // of which only the notes' colours count
  int prepared, digesting;
  char digests[2][REMOTE_HASH];

  // The play
  int waiting, loaded;     // for the start; and the room knows
  int running, off;        // left before its end, or never begun
  int slept;               // the console did, since the play screen came
  double zero_at;
  double leave_by;         // a second press leaves until then
  float leave_left;
  RemotePlayout playout;
  double progress_ms;      // up to where the player's drum is complete
  int over, to_finish;     // the song is; and the room does not know yet
  RemoteStats stats;
  int counted;             // the outcome is there
  RemoteOutcome outcome;
} s;

int remote_play_on(void) { return s.round != 0; }
const RemoteState* remote_play_now(void) { return s.now; }

// The round as the session has it; NULL once that is at another.
static const RemoteRound* mine(void) { return s.now && s.now->play.round == s.round ? &s.now->play : NULL; }
static double frame_at(const OtpvGame* g) { return g->told_sec > 0 ? g->told_sec : grpc_now(); }

double remote_play_clock_ms(const OtpvGame* g) {
  return s.round && s.running && g->song_running ? remote_zero_song_ms(s.zero_at, grpc_now(), g->seats[0].chart.offset_ms) : NAN;
}

static void go_back(OtpvGame* g) {
  if (s.off) return;
  s.off = 1;
  s.waiting = 0;
  if (g->screen == OTPV_SCREEN_PLAY) emit(g, OTPV_ACT_STOP_SONG, NULL, 0, NULL, 0, 0, 0, 0);
  switch_scene(g, way_back(g));
}

// RemoteMode.LeaveAsked
static int leaves(const OtpvGame* g, int pressed) {
  if (!pressed) return 0;
  if (s.leave_left > 0) return 1;
  s.leave_by = frame_at(g) + LEAVE_CONFIRM_SEC;
  s.leave_left = LEAVE_CONFIRM_SEC;
  return 0;
}

// ---------------------------------------------------------------- the loading

static int by_number(const void* a, const void* b) { return *(const int*)a - *(const int*)b; }

// ChartModifiers.Apply: which notes ランダム turns over, another draw for every play.
static void draw_colours(Replay* out, const OtpvLoadedChart* c, int random) {
  uint64_t seed = (uint64_t)(grpc_now() * 1e6) * 6364136223846793005ull + (uintptr_t)c;
  out->flipped = (int*)malloc(sizeof(int) * (size_t)(c->note_count + 1));
  out->flipped_count = 0;
  for (int i = 0; out->flipped && random && i < c->note_count; ++i) {
    if (c->notes[i].kind < OTPV_NOTE_DON || c->notes[i].kind > OTPV_NOTE_BIG_KA) continue;
    seed = seed * 6364136223846793005ull + 1442695040888963407ull;
    if ((double)(seed >> 33) / 2147483648.0 < (random == 2 ? 0.5 : 0.3)) out->flipped[out->flipped_count++] = c->notes[i].number;
  }
  if (out->flipped_count) qsort(out->flipped, (size_t)out->flipped_count, sizeof(int), by_number);
}

static int say_prepared(OtpvGame* g) {
  const RemoteSetup* const own = &s.seats[s.own].setup;
  if (!s.turned[0].flipped) {
    const OtpvLoadedChart* chart = song_ahead_chart(0);
    OtpvLoadedChart here;
    const int reads = !chart && pictures_are_at_once();  // nobody reads ahead there
    if (reads && songlib_load_side(&s.song, g->seats[0].sel_course, own->side, &here)) chart = &here;
    if (!chart) return -1;
    draw_colours(&s.turned[0], chart, own->random);
    if (reads) songlib_free_chart(&here);
    if (!s.turned[0].flipped) return -1;
  }
  OnlinePrepare files;
  online_prepare_state(&files);
  return remote_prepared(files.audio_hash, s.turned[0].flipped, s.turned[0].flipped_count);
}

static void failed(void* of, OtpvGame* g, const char* code) {
  (void)of;
  (void)g;
  remote_load_failed(code);
}

static int cannot_be_played(OtpvGame* g) {
  failed(NULL, g, "CHART_LOAD_FAILED");
  g->loading_error = 0;
  curtain_status(tr("无法加载谱面"), 1);
  return 1;
}

static int loads(void* of, OtpvGame* g, uint32_t pressed) {
  (void)of;
  const RemoteRound* const r = mine();
  if (s.off || !r || g->loading_error >= 0) return 1;
  if (!s.prepared) {
    s.prepared = say_prepared(g);
    if (s.prepared < 0) return cannot_be_played(g);
    if (!s.prepared) return 1;
  }
  if (!r->flipped_known) {  // PreparePartner
    if (pressed & OTPV_BTN_CROSS) remote_leave_play();
    return 1;
  }
  if (!s.digesting) {
    Replay* const theirs = &s.turned[1];
    theirs->flipped = (int*)malloc(sizeof(int) * (size_t)(r->flipped_count + 1));
    if (!theirs->flipped) return cannot_be_played(g);
    if (r->flipped_count) memcpy(theirs->flipped, r->flipped, sizeof(int) * (size_t)r->flipped_count);
    theirs->flipped_count = r->flipped_count;
    qsort(theirs->flipped, (size_t)theirs->flipped_count, sizeof(int), by_number);
    RemoteChart charts[2];
    for (int place = 0; place < 2; ++place) {
      const Replay* const turned = &s.turned[place != s.own];
      charts[place] = (RemoteChart){s.seats[place].setup, turned->flipped, turned->flipped_count};
    }
    s.digesting = remote_charts_begin(s.song.tja_path, s.song.offset_sec, charts);
    if (!s.digesting) return 1;
  }
  const int ready = remote_charts_ready(s.digests);
  if (ready < 0) return cannot_be_played(g);
  return !ready;
}

static void shut(void* of, OtpvGame* g) {
  (void)of;
  (void)g;
  skin_evict("multi/");
  skin_expect_too("multi/panel.png");
  skin_expect_too("multi/plate.png");
}

// ---------------------------------------------------------------- the play

// RemoteMode.Options
static int prepare(void* of, OtpvSeat* seat, int second) {
  (void)of;
  const RemoteSetup* const setup = &s.seats[second ? 1 - s.own : s.own].setup;
  seat->opt_speed = setup->speed;
  seat->opt_inverse = setup->inverse;
  seat->opt_display = setup->display;
  seat->opt_random = setup->random;
  if (second) seat->opt_neiro = NEIRO_MUTE;
  s.turned[second].inverse = setup->inverse;
  replay_apply(&s.turned[second], &seat->chart);
  return 1;
}

static void begin(void* of, OtpvGame* g, OtpvSeat* seat) {
  (void)of;
  (void)g;
  static const RemoteInputs NONE = {.complete_ms = -INFINITY};
  const RemoteRound* const r = mine();
  remote_playout_make(&s.playout, r ? &r->partner : &NONE, r ? r->delay_sec : 0, seat->chart.offset_ms);
  s.progress_ms = -INFINITY;
  s.waiting = 1;
}

// RemoteMode.Ready
static int starts(void* of, OtpvGame* g, int leave) {
  (void)of;
  const RemoteRound* const r = mine();
  if (s.off) return 0;
  if (!r || r->abandoned) return go_back(g), 0;
  const double lead_sec = lead_in_ms(g) / 1000, now = frame_at(g);
  if (s.slept || g->suspended) return remote_leave_play(), go_back(g), 0;
  if (!s.loaded) s.loaded = remote_loaded(s.digests[0], s.digests[1], lead_sec);
  if (!r->has_start) {
    if (leaves(g, leave)) remote_leave_play(), go_back(g);
    return 0;
  }
  const int in_time = remote_in_time(s.now, now, lead_sec);
  if (!remote_answer_start(in_time)) return 0;
  if (!in_time) return go_back(g), 0;
  s.waiting = 0;
  s.running = 1;
  s.zero_at = r->zero_at;
  g->song_ms = remote_zero_song_ms(s.zero_at, now, g->seats[0].chart.offset_ms) - game_audio_offset_ms(g);
  emit(g, OTPV_ACT_START_SONG_AT, NULL, s.zero_at, NULL, 0, 0, 0, 0);
  return 1;
}

// RemoteMode.Update
static int goes_on(void* of, OtpvGame* g, int leave) {
  (void)of;
  const RemoteRound* const r = mine();
  if (s.off) return 0;
  // Agreed, but the partner could not start or the room is gone before the music began; or the server says so later, to a
  // player who was cut off meanwhile.
  if (r && r->abandoned && (frame_at(g) < s.zero_at || r->voided)) return go_back(g), 0;
  // Nobody can say what the presses would have been while the console slept.
  if (leaves(g, leave) || s.slept || g->suspended) return remote_leave_play(), go_back(g), 0;
  return 1;
}

static int strikes_of(const OtpvSeat* seat) { return seat->input_count < ONLINE_MAX_INPUTS ? seat->input_count : ONLINE_MAX_INPUTS; }

static void play(void* of, OtpvGame* g, OtpvSeat* seat) {
  (void)of;
  const OtpvSeat* const own = &g->seats[0];
  if (!s.over) {  // RemoteMode.Played
    s.progress_ms = fmax(s.progress_ms, own->advanced_ms - own->played.judge_offset_ms - own->chart.offset_ms);
    remote_report(own->inputs, strikes_of(own), s.progress_ms);
  }
  RemotePlayout* const p = &s.playout;
  double at;
  int is_ka, is_right;
  remote_follow(s.now, s.round, p, frame_at(g));
  remote_playout_frame(p, g->song_ms);
  while (remote_playout_take(p, &at, &is_ka, &is_right)) strike_at(g, seat, at, is_ka, is_right, p->silent);
  if (p->advances) advance_to(g, seat, p->advance_ms, p->restored);
}

static int ends(void* of, const OtpvGame* g, const OtpvSeat* seat) {
  (void)of;
  double good, ok, bad;
  play_windows(g, seat, &good, &ok, &bad);
  return remote_playout_reached(&s.playout, seat->chart.duration_ms + bad);
}

// RemoteOutcome.StatsOf
static RemoteStats stats_of(const OtpvSeat* seat) {
  return (RemoteStats){.score = seat->score, .good = seat->good, .ok = seat->ok, .bad = seat->bad, .max_combo = seat->max_combo, .rolls = seat->rolls,
                       .ad_lib_good = seat->adlib_good, .ad_lib_ok = seat->adlib_ok, .mines = seat->mines, .gauge = seat->gauge,
                       .cleared = seat->res_clear, .crown = stored_crown(seat)};
}

static void finished(void* of, OtpvGame* g) {
  (void)of;
  const RemoteRound* const r = mine();
  s.over = 1;
  s.stats = stats_of(&g->seats[0]);
  s.to_finish = !remote_finish(&s.stats, s.progress_ms);
  if (r) snprintf(s.match, sizeof s.match, "%s", r->match);
  s.seat.match = s.match[0] ? s.match : NULL;
}

// ---------------------------------------------------------------- how it ended

// The partner's seat, taken through the rest of what they struck: what is counted of it does not depend on when.
static void recount(OtpvGame* g, const RemoteInputs* all) {
  OtpvSeat* const seat = &g->seats[1];
  const double offset_ms = seat->chart.offset_ms;
  for (int i = s.playout.next; i < all->count; ++i) {
    const OnlineInput* const in = &all->inputs[i];
    strike_at(g, seat, in->ms + offset_ms, in->type == 0 || in->type == 3, in->type >= 2, 1);
  }
  s.playout.next = all->count;
  advance_to(g, seat, all->final_ms + offset_ms, 1);
  take_result(g, seat);
  s.outcome.recounted = stats_of(seat);
  s.outcome.has_recounted = 1;
}

static void follow_outcome(OtpvGame* g) {
  RemoteOutcome* const o = &s.outcome;
  const RemoteRound* const r = mine();
  if (r) {
    o->line = r->line;
    o->partner_state = r->partner_state;
    if (r->has_stats) o->has_partner = 1, o->partner = r->stats;
    if (!o->has_recounted && remote_inputs_whole(&r->partner) && g->seats[1].has_chart) {
      recount(g, &r->partner);
      char line[256] = "remote: the partner's count differs from the one made here: ";
      const size_t at = strlen(line);
      if (o->has_partner && remote_differences(&o->partner, &o->recounted, line + at, sizeof line - at)) log_line("%s", line);
    }
  }
  remote_outcome_say(o);
}

static void result(void* of, OtpvGame* g, int record) {
  (void)of;
  s.counted = 1;
  RemoteOutcome* const o = &s.outcome;
  memset(o, 0, sizeof *o);
  o->round = s.round;
  o->seat = s.own;
  memcpy(o->seats, s.seats, sizeof o->seats);
  snprintf(o->match, sizeof o->match, "%s", s.match);
  snprintf(o->title, sizeof o->title, "%s", s.song.title);
  snprintf(o->subtitle, sizeof o->subtitle, "%s", visible_subtitle(s.song.subtitle));
  o->own = s.stats;
  o->own_record = record && online_takes_remote(&s.song);
  follow_outcome(g);
}

// ---------------------------------------------------------------- RemoteHudView

static const char* notice(void) {
  const RemoteRound* const r = mine();
  if (!r || r->line == REMOTE_LINE_LOST) return tr("连接中断");
  if (r->line == REMOTE_LINE_AWAY || r->partner_state == REMOTE_PARTNER_AWAY) return tr("等待重连");
  return r->partner_state == REMOTE_PARTNER_LEFT ? tr("对方已离开") : NULL;
}

static void draw(void* of, const OtpvGame* g) {
  (void)of;
  (void)g;
  static const float LANE_TOP[2] = {288, 552};  // LaneNotice
  const char* const cut = notice();
  if (cut) {
    const float top = LANE_TOP[1 - s.own];
    gfx_rect(DSX(498), DSY(top), DSW(1422), DSH(240), OTPV_RGBA(0, 0, 0, 191));
    sel_text_c(498 + 711, top + 120, 72, WHITE, 1, cut);
  }
  if (s.waiting) {
    plate_panel(960, 540, 980, 110, WHITE);
    plate_label_in(tr("正在等待同伴…"), 44, 960, 540, 964, WHITE, 1, 0);
  }
  if (s.leave_left > 0 && !s.off) {
    plate_panel(960, 1010, 980, 90, WHITE);
    plate_label_in(tr("再按一次离开本局。"), 34, 960, 1010, 964, WHITE, 1, 0);
  }
  plate_plate(54, 26, 80, 48, PLATE_ROSE);
  plate_label_in(TRC("play", "退出"), 22, 54, 26, 54, OTPV_RGB(0, 0, 0), 0, 0);  // as in room_play_draw
}

static void draw_ahead(void* of) {
  (void)of;
  const char* const cuts[] = {tr("连接中断"), tr("等待重连"), tr("对方已离开")};
  for (int i = 0; i < 3; ++i) sel_text_c(960, 540, 72, WHITE, 1, cuts[i]);
  plate_label_in(tr("正在等待同伴…"), 44, 960, 540, 964, WHITE, 1, 0);
  plate_label_in(tr("再按一次离开本局。"), 34, 960, 1010, 964, WHITE, 1, 0);
}

// ---------------------------------------------------------------- the round

static void frame(void* of, OtpvGame* g, float dt_sec) {
  (void)of;
  (void)dt_sec;
  s.now = remote_look();
  if (g->suspended && g->screen == OTPV_SCREEN_PLAY) s.slept = 1;
  s.leave_left = fmaxf(0, (float)(s.leave_by - frame_at(g)));
  if (s.to_finish) s.to_finish = !remote_finish(&s.stats, s.progress_ms);
  if (s.counted) follow_outcome(g);
  if (g->screen != OTPV_SCREEN_LOADING || g->cover || s.off || g->loading_error >= 0 || g->loading_timer < CURTAIN_SEC) return;
  // SongLoadingScene.GivenUp: whatever is under way is dropped, and no failure is shown.
  const RemoteRound* const r = mine();
  if (r && !r->abandoned) return;
  if (g->loading_files) online_cancel_prepare();
  curtain_status("", 0);
  go_back(g);
}

static void leave(void* of) {
  OtpvSeat* const seat = &((OtpvGame*)of)->seats[0];
  seat->opt_speed = s.kept.speed;
  seat->opt_inverse = s.kept.inverse;
  seat->opt_display = s.kept.display;
  seat->opt_random = s.kept.random;
  seat->sel_course = s.kept.course;
  remote_charts_drop();
  for (int i = 0; i < 2; ++i) free(s.turned[i].flipped), s.turned[i].flipped = NULL;
  s.round = 0;
}

static int slot_of(const OtpvSongEntry* song, int course) {
  for (int i = 0; i < song->num_courses; ++i)
    if (song->courses[i].course_id == course) return i;
  return -1;
}

int remote_play_launch(OtpvGame* g, const RemoteState* now, OtpvScreen back) {
  if (!s.round) {
    const RemoteRound* const r = &now->play;
    if (!now->has_match) s.launched = 0;
    if (g->cover || !now->has_match || !r->round || r->round == s.launched || r->over || r->abandoned) return 0;
    s.launched = r->round;
    const char* code;
    const OtpvSongEntry* const song = remote_song(now, g->songs, g->song_count, &code);
    const RemoteSetup *const own = &r->seats[r->seat].setup, *const theirs = &r->seats[1 - r->seat].setup;
    const int slot = song ? slot_of(song, own->course) : -1, second = song ? slot_of(song, theirs->course) : -1;
    if (slot < 0 || second < 0 || !r->seats[1 - r->seat].there) {
      remote_load_failed("LOAD_FAILED");
      return 0;
    }
    OtpvSeat* const seat = &g->seats[0];
    play_with(g, NULL);
    const int launched = s.launched;
    memset(&s, 0, sizeof s);
    s.launched = launched;
    s.now = now;
    s.own = r->seat;
    s.song = *song;
    s.song.search = NULL;  // the library's, or the session's
    memset(s.song.names, 0, sizeof s.song.names);
    memcpy(s.seats, r->seats, sizeof s.seats);
    s.song.courses[slot].level = own->level;
    s.kept.speed = seat->opt_speed, s.kept.inverse = seat->opt_inverse, s.kept.display = seat->opt_display, s.kept.random = seat->opt_random;
    s.kept.course = seat->sel_course;
    s.seat = (SecondSeat){.name = s.seats[1 - s.own].name[0] ? s.seats[1 - s.own].name : tr("同伴"), .plate = remote_partner_plate(g), .dress = remote_partner_don(g), .own_below = s.own == 1,
                          .song = &s.song, .course = second, .side = theirs->side, .own_side = own->side,
                          .activity = "remote", .muted = 1, .behind = 1, .fade = PARTNER_FADE, .stays = 1, .leaves = 1, .stage_seed = r->stage_seed,
                          .match_seat = s.own + 1, .back = back, .of = g, .prepare = prepare, .begin = begin, .play = play, .ends = ends,
                          .leave = leave, .frame = frame, .shut = shut, .loads = loads, .failed = failed, .starts = starts,
                          .goes_on = goes_on, .finished = finished, .result = result, .draw = draw, .draw_ahead = draw_ahead};
    remote_outcome_say(NULL);
    g->dan_mode = g->practice_mode = g->loading_over_play = 0;
    g->round_leave = 0;
    seat->auto_play = 0;
    seat->sel_course = slot;
    play_with(g, &s.seat);
    s.round = r->round;
  }
  load_song(g);
  return 1;
}

#endif  // OTPV_ROOMS
