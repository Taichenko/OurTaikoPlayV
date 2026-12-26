// Play.Dan (DanPlayScene.cs, DanLoadingCover.cs, SoulGauge.Dan, EndingView.BeginDan): the songs of a course one
// after another on the lane of game.c. It loads all of them behind its own cover, and keeps what goes on from
// one to the next: the gauge, the counts, the combo and the exams under the lane.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "branch.h"
#include "dan_clips.h"
#include "don3d.h"
#include "draw.h"
#include "game_parts.h"
#include "online.h"
#include "skin.h"
#include "song_measure.h"

#define FRAME_MS (1000.0 / 60.0)
#define CLOSE_MS 300.0
#define OPEN_SEC 0.4f
#define LEAST_MS 2000.0   // SongLoadingScene.minimumSeconds
#define ERROR_MS 3000.0   // SongLoadingScene.errorSeconds
#define WAIT_SEC 0.05f    // SceneSwitcher: the new scene runs that long under the cover
#define LONGEST_TAIL_MS 20000.0
#define INFO "game/dan_info/"

static float clamp01(double v) { return v < 0 ? 0 : v > 1 ? 1 : (float)v; }

OtpvSongEntry* dan_song_entry(const OtpvGame* g) { return &g->dan->course->songs[g->dan->song].song; }
int dan_song_slot(const OtpvGame* g) { return g->dan->course->songs[g->dan->song].slot; }

void dan_drop_songs(OtpvGame* g) {
  DanScenes* d = g->dan;
  for (int i = 0; i < DAN_SONGS; ++i) {
    if (d->has_chart[i]) songlib_free_chart(&d->charts[i]);
    d->has_chart[i] = 0;
    free_play(&d->results[i].play);
  }
  memset(d->results, 0, sizeof d->results);
  d->result_count = 0;
}

// ---------------------------------------------------------------- loading

void dan_begin(OtpvGame* g, int over_play) {
  DanScenes* d = g->dan;
  if (!d->course) return;
  dan_drop_songs(g);
  d->load_ms = 0;
  d->load_over_play = over_play;
  d->load_song = d->load_files = d->load_closed = 0;
  d->load_failed_at = -1;
  g->measure_wait = 0;
  d->load_status[0] = 0;
  d->load_picture = 0;
  d->open_sec = -1;
  g->loading_step = g->settling = 0;
  g->stage_chosen = g->stage_ask.count = 0;
  g->screen = OTPV_SCREEN_DAN_LOADING;
  expect_screen(OTPV_SCREEN_DAN_LOADING);
}

static void fail(DanScenes* d, const char* why) {
  if (why) snprintf(d->load_status, sizeof d->load_status, "%s", why);
  d->load_failed_at = d->load_ms;
}

// The files of a server's song, once each. 1 when they are here.
static int fetch_song(DanScenes* d, int i, uint32_t pressed) {
  DanSong* s = &d->course->songs[i];
  if (!s->song.server || s->song.tja_path[0]) return 1;
  for (int k = 0; k < i; ++k) {
    const OtpvSongEntry* other = &d->course->songs[k].song;
    if (other->server != s->song.server || strcmp(other->online_id, s->song.online_id)) continue;
    memcpy(s->song.tja_path, other->tja_path, sizeof s->song.tja_path);
    memcpy(s->song.ogg_path, other->ogg_path, sizeof s->song.ogg_path);
    s->song.offset_sec = other->offset_sec;
    memcpy(d->lyrics[i], d->lyrics[k], sizeof d->lyrics[i]);
    return 1;
  }
  if (!d->load_files) {
    online_prepare(&s->song);
    d->load_files = 1;
    return 0;
  }
  if (pressed & OTPV_BTN_CROSS) online_cancel_prepare();
  OnlinePrepare files;
  online_prepare_state(&files);
  snprintf(d->load_status, sizeof d->load_status, "%s", files.status);
  if (files.state < 0) fail(d, NULL);
  if (files.state <= 0) return 0;
  snprintf(s->song.tja_path, sizeof s->song.tja_path, "%s", files.tja_path);
  snprintf(s->song.ogg_path, sizeof s->song.ogg_path, "%s", files.ogg_path);
  snprintf(d->lyrics[i], sizeof d->lyrics[i], "%s", files.lyrics_path);
  s->song.offset_sec = files.offset_sec;
  d->load_files = 0;
  d->load_status[0] = 0;
  return 1;
}

static const struct { const char* path; int from, to; } PICTURES[] = {
    {"game/lane/dan_lane_cover.png", 0, 0}, {"game/lane/dan_between_fusuma.png", 0, 0}, {"game/gauge_dan/border.png", 0, 0},
    {"game/gauge_dan/rainbow.png", 0, 0}, {INFO "info_background.png", 0, 0}, {INFO "exam_bg.png", 0, 0},
    {INFO "exam_badge/%d.png", 0, 3}, {INFO "exam_frame_back_all.png", 0, 0}, {INFO "exam_frame_front_all.png", 0, 0},
    {INFO "exam_overlay_%d.png", 1, 2}, {INFO "exam_red.png", 0, 0}, {INFO "exam_gold.png", 0, 0}, {INFO "exam_down80.png", 0, 0},
    {INFO "exam_max.png", 0, 0}, {INFO "exam_fail.png", 0, 0}, {INFO "exam_failed.png", 0, 0}, {INFO "exam_rainbow.png", 0, 0},
    {INFO "exam_rainbow_all.png", 0, 0}, {INFO "value_counter/%d.png", 0, 9}, {INFO "exam_sub_bg.png", 0, 0},
    {INFO "exam_sub_track.png", 0, 0}, {INFO "exam_sub_front.png", 0, 0}, {INFO "exam_sub_chip/%d.png", 0, 1},
    {INFO "exam_sub_red.png", 0, 0}, {INFO "exam_sub_gold.png", 0, 0}, {INFO "exam_sub_down80.png", 0, 0},
    {INFO "exam_sub_max.png", 0, 0}, {INFO "exam_sub_rainbow.png", 0, 0}, {INFO "exam_sub_counter/%d.png", 0, 9},
    {INFO "gauge_border_plate.png", 0, 0}, {INFO "gauge_border_cell.png", 0, 0}, {"game/ending/dan_pass.png", 0, 0},
    {"game/ending/dan_pass_white.png", 0, 0}, {"game/ending/dan_pass_%d.png", 0, 1}, {"game/ending/dan_fail.png", 0, 0},
    {"game/ending/dan_fail_drop.png", 0, 0}};

// The next of them; 0 when all are in.
static int load_picture(DanScenes* d) {
  int at = d->load_picture++;
  for (size_t i = 0; i < sizeof PICTURES / sizeof *PICTURES; ++i) {
    const int n = PICTURES[i].to - PICTURES[i].from + 1;
    if (at >= n) {
      at -= n;
      continue;
    }
    char path[96];
    snprintf(path, sizeof path, PICTURES[i].path, PICTURES[i].from + at);
    skin_get(path);
    return 1;
  }
  return 0;
}

// SoulGauge.Dan: every song's rules averaged over the notes of them all.
static void share_gauge(DanScenes* d) {
  int notes[3] = {0, 0, 0}, judged[DAN_SONGS] = {0};
  float inverse = 0, damage = 0;
  const int songs = d->course->song_count;
  for (int i = 0; i < songs; ++i) {
    const OtpvLoadedChart* c = &d->charts[i];
    for (int k = 0; k < c->note_count; ++k) {
      const OtpvNote* n = &c->notes[k];
      if (n->kind == OTPV_NOTE_MINE || n->kind == OTPV_NOTE_ADLIB || n->kind == OTPV_NOTE_ROLL || n->kind == OTPV_NOTE_BIG_ROLL ||
          n->kind == OTPV_NOTE_BALLOON || n->kind == OTPV_NOTE_KUSUDAMA) continue;
      for (int r = 0; r < 3; ++r) notes[r] += branch_on_route(c, n->branch, n->route, r);
      judged[i] += branch_on_route(c, n->branch, n->route, 2);  // ShinuchiScoring.JudgeableNotes
    }
    const int level = (int)floor(c->level);
    inverse += 1 / (level <= 7 ? 70.7f : level == 8 ? 70.0f : 75.0f);
    damage += (level <= 8 ? 0.625f : 2.0f) / (float)songs;
  }
  const float rate = (float)songs / inverse, volume[3] = {1, 0.5f, -damage};
  float finite = 0.4f;
  for (int r = 0; r < 3; ++r) {
    const float most = (float)notes[r] * (rate / 100);
    if (most > 0) finite = (float)(10000.0 / (double)most / 100);
    for (int j = 0; j < 3; ++j) d->gauge_inc[r][j] = truncf(finite * volume[j] * (most > 0 ? 1 : 3) * 10000) / 10000;
  }
  dan_progress_start(&d->progress, d->course, judged);
}

int dan_border_cell(const OtpvGame* g) {
  const DanCourse* c = g->dan->course;
  for (int i = 0; i < c->exam_count; ++i)
    if (c->exams[i].type == DAN_GAUGE) {
      const int red = c->exams[i].course.red;
      return red <= 0 ? 0 : red / 2 < 1 ? 1 : red / 2 > 50 ? 50 : red / 2;
    }
  return 0;
}

static void start_play(OtpvGame* g) {
  DanScenes* d = g->dan;
  share_gauge(d);
  d->song = 0;
  memset(&d->carry, 0, sizeof d->carry);
  memset(&d->kept, 0, sizeof d->kept);
  d->play_ms = 0;
  d->failed_out = d->auto_used = 0;
  start_song(g);
  if (g->screen != OTPV_SCREEN_PLAY) {
    fail(d, tr("无法加载谱面"));
    return;
  }
  d->open_sec = -WAIT_SEC;
}

void dan_update_loading(OtpvGame* g, float dt_sec, uint32_t pressed) {
  OtpvSeat* const seat = &g->seats[0];
  DanScenes* d = g->dan;
  d->load_ms += dt_sec * 1000.0;
  if (d->load_ms < CLOSE_MS) {
    g->sel_ms += dt_sec * 1000.0;
    return;
  }
  if (!d->load_closed) {
    d->load_closed = 1;
    d->load_ms = CLOSE_MS;
    if (!d->load_over_play) dan_leave_select(g);
    if (seat->has_chart) songlib_free_chart(&seat->chart);
    seat->has_chart = 0;
    g->paused = 0;
    skin_evict("dan_select/");
    skin_evict("dan_result/");
    skin_get("dan_loading/loading_dan/night.png");
    return;
  }
  if (g->cover) return;
  if (d->load_failed_at >= 0) {
    if (d->load_ms - d->load_failed_at >= ERROR_MS) switch_scene(g, OTPV_SCREEN_DAN_SELECT);
    return;
  }
  const int loading = preload_play(g) || load_picture(d);
  if (d->load_song < d->course->song_count) {
    const int i = d->load_song;
    if (!fetch_song(d, i, pressed)) return;
    d->has_chart[i] = songlib_load_chart(&d->course->songs[i].song, d->course->songs[i].slot, &d->charts[i]);
    if (!d->has_chart[i]) fail(d, tr("无法加载谱面"));
    if (++d->load_song == d->course->song_count) {
      MeasureAsk asks[DAN_SONGS];
      for (int k = 0; k < d->load_song; ++k) {
        const OtpvSongEntry* s = &d->course->songs[k].song;
        asks[k] = (MeasureAsk){.path = s->ogg_path, .song = g->settings.auto_offset ? s : NULL};
      }
      song_measure_ask(asks, d->load_song);
    }
    return;
  }
  if (loading || d->load_ms < CLOSE_MS + LEAST_MS) return;
  for (int i = 0; i < d->course->song_count; ++i)
    if (wait_for_measure(g, d->course->songs[i].song.ogg_path, pressed)) {
      snprintf(d->load_status, sizeof d->load_status, "%s", tr("正在加载音频…"));
      return;
    }
  d->load_status[0] = 0;
  start_play(g);
}

static void draw_cover(const OtpvGame* g, double ms, float alpha) {
  static const int PLAQUE[7] = {0, 0, 1, 2, 3, 4, 6};  // DanLoadingCover.plaques
  const DanScenes* d = g->dan;
  const double f = 36 + ms / FRAME_MS;
  const float a = clamp01((f - 44) / 20) * alpha;
  char path[64];
  if (alpha >= 1) gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_RGB(0, 0, 0));
  sel_tex("dan_loading/loading_dan/night.png", 0, -106 - 0.625f * (float)fmin(179, fmax(0, f - 36)), 1920, 1300, white_a(alpha));
  const int color = d->course->color < 0 ? 0 : d->course->color > 6 ? 6 : d->course->color;
  snprintf(path, sizeof path, "dan_loading/loading_dan/plaque/%d.png", PLAQUE[color]);
  if (a > 0) sel_tex(path, 1557, 40, 280, 560, white_a(a));
  if (a > 0) dan_draw_vertical(1697.5f, 319, 200, 440, 96, 36, 1.35f, white_a(a), 1, d->course->title);
  const float dark = clamp01(1 - (f - 36) / 29) * alpha;
  if (dark > 0) gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, with_alpha(OTPV_RGB(0, 0, 0), dark));
  if (d->load_status[0])
    sel_text_fit(960, 1000, 34, 1800, d->load_failed_at >= 0 ? OTPV_RGB(255, 89, 89) : white_a(alpha), 1, d->load_status);
}

void dan_draw_loading(const OtpvGame* g) {
  const DanScenes* d = g->dan;
  if (d->load_closed) {
    draw_cover(g, d->load_ms - CLOSE_MS, 1);
    return;
  }
  if (d->load_over_play) render_play(g);
  else dan_draw_select(g);
  gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, with_alpha(OTPV_RGB(0, 0, 0), clamp01(d->load_ms / CLOSE_MS)));
}

// ---------------------------------------------------------------- the play

int dan_covered(const OtpvGame* g) { return g->dan->open_sec > -1 && g->dan->open_sec < OPEN_SEC; }

void dan_run_covered(OtpvGame* g, float dt_sec) {
  DanScenes* d = g->dan;
  if (!dan_covered(g)) return;
  d->open_sec += dt_sec;
  d->load_ms += dt_sec * 1000.0;
  if (d->open_sec < OPEN_SEC) return;
  d->open_sec = OPEN_SEC;
  skin_expect(NULL);
  skin_evict("dan_loading/");
}

void dan_draw_cover(const OtpvGame* g) {
  if (dan_covered(g)) draw_cover(g, g->dan->load_ms - CLOSE_MS, clamp01(1 - g->dan->open_sec / OPEN_SEC));
}

int dan_accepts_hits(const OtpvGame* g) { return !g->dan->song_over; }

// What the song at hand has counted.
static DanStats counted(const OtpvGame* g, const OtpvSeat* seat) {
  const DanStats* c = &g->dan->carry;
  return (DanStats){.good = seat->good - c->good, .ok = seat->ok - c->ok, .bad = seat->bad - c->bad, .rolls = seat->rolls - c->rolls,
                    .score = seat->score - c->score, .max_combo = seat->combo_top, .adlib_good = seat->adlib_good - c->adlib_good,
                    .adlib_ok = seat->adlib_ok - c->adlib_ok, .mines = seat->mines - c->mines};
}

static int percent(const OtpvSeat* seat) { return (int)floor(seat->gauge / 100 + 1e-6); }

void dan_song_started(OtpvGame* g) {
  OtpvSeat* const seat = &g->seats[0];
  DanScenes* d = g->dan;
  memcpy(seat->gauge_inc, d->gauge_inc, sizeof seat->gauge_inc);
  seat->good = d->carry.good;
  seat->ok = d->carry.ok;
  seat->bad = d->carry.bad;
  seat->rolls = d->carry.rolls;
  seat->score = d->carry.score;
  seat->adlib_good = d->carry.adlib_good;
  seat->adlib_ok = d->carry.adlib_ok;
  seat->mines = d->carry.mines;
  seat->gauge = seat->gauge_prev_points = d->kept.gauge;
  seat->combo = seat->combo_carried = seat->combo_top = d->kept.combo;
  seat->play_rank = d->kept.rank;
  seat->play_rank_changed_ms = d->kept.rank_changed_ms;
  d->song_over = d->doors_opened = 0;
  d->doors_ms = -1;
  const DanStats none = {0};
  dan_progress_update(&d->progress, &none, percent(seat));
}

static void end_song(OtpvGame* g) {
  OtpvSeat* const seat = &g->seats[0];
  DanScenes* d = g->dan;
  const DanStats s = counted(g, seat);
  d->song_over = 1;
  d->song_over_ms = d->play_ms;
  dan_progress_update(&d->progress, &s, percent(seat));
  if (dan_progress_end_song(&d->progress)) sfx(g, OTPV_ACT_SFX_DAN_FAILED);
  if (d->progress.ended && d->song + 1 < d->course->song_count) d->failed_out = 1;
  d->auto_used |= seat->auto_used || seat->played.judge_custom;
  // PlayResult.From, StoredCrown; the song counts as cleared unless the course failed on it
  DanSongResult* r = &d->results[d->result_count++];
  const int full = s.bad == 0 && s.mines == 0 && s.good + s.ok > 0;
  r->crown = full ? (s.ok == 0 ? 3 : 2) : !d->failed_out;
  r->score = s.score;
  r->rank = score_rank_from_kiwami(s.score, seat->kiwami_threshold);
  r->counts[0] = s.good;
  r->counts[1] = s.ok;
  r->counts[2] = s.bad;
  r->counts[3] = s.rolls;
  if (seat->auto_used || seat->played.judge_custom || !dan_song_entry(g)->server) return;
  r->play = make_play(g, seat, r->crown);
  r->play.good = s.good;
  r->play.ok = s.ok;
  r->play.bad = s.bad;
  r->play.rolls = s.rolls;
  r->play.adlib_good = s.adlib_good;
  r->play.adlib_ok = s.adlib_ok;
  r->play.mines = s.mines;
}

static void next_song(OtpvGame* g) {
  OtpvSeat* const seat = &g->seats[0];
  DanScenes* d = g->dan;
  const DanStats s = counted(g, seat);
  d->carry.good += s.good;
  d->carry.ok += s.ok;
  d->carry.bad += s.bad;
  d->carry.rolls += s.rolls;
  d->carry.score += s.score;
  d->carry.adlib_good += s.adlib_good;
  d->carry.adlib_ok += s.adlib_ok;
  d->carry.mines += s.mines;
  d->kept.gauge = seat->gauge;
  d->kept.combo = seat->combo;
  d->kept.rank = seat->play_rank;
  d->kept.rank_changed_ms = seat->play_rank_changed_ms;
  dan_progress_next(&d->progress);
  ++d->song;
  start_song(g);
}

static void finish(OtpvGame* g) {
  OtpvSeat* const seat = &g->seats[0];
  DanScenes* d = g->dan;
  d->verdict = dan_verdict(&d->progress);
  d->gauge_points = seat->gauge;
  seat->ending_crown = d->verdict > 0;
  g->ending_duration = 3.0f;
  g->ending_active = 1;
  g->ending_t = 0;
  don3d_ending(d->verdict > 0, dan_total(&d->progress).bad);
  sfx(g, d->verdict > 0 ? OTPV_ACT_SFX_ENDING_CLEAR : OTPV_ACT_SFX_ENDING_FAIL);
}

void dan_run(OtpvGame* g, float dt_sec) {
  OtpvSeat* const seat = &g->seats[0];
  DanScenes* d = g->dan;
  const double ms = dt_sec * 1000.0, late = seat->auto_play ? 0 : fmax(0, seat->played.judge_offset_ms);
  d->play_ms += ms;
  if (d->doors_ms < 0) {
    d->doors_ms = 0;
    sfx(g, OTPV_ACT_SFX_DAN_DOORS_CLOSE);
  } else {
    d->doors_ms += ms;
  }
  if (!d->doors_opened && d->doors_ms >= DAN_BETWEEN_OPEN_MS) {
    d->doors_opened = 1;
    sfx(g, OTPV_ACT_SFX_DAN_DOORS_OPEN);
  }
  if (!d->song_over) {
    const DanStats s = counted(g, seat);
    if (dan_progress_update(&d->progress, &s, percent(seat))) sfx(g, OTPV_ACT_SFX_DAN_FAILED);
    const double window = seat->chart.course_id <= 1 ? 125.125 : 108.442;  // JudgeWindows.Standard
    if (play_now_ms(g, seat) > seat->chart.duration_ms + late + window) end_song(g);
  } else if (d->progress.ended) {
    if (g->song_ms >= seat->chart.duration_ms + 2000 + late) finish(g);
  } else if (g->music_over || d->play_ms - d->song_over_ms >= LONGEST_TAIL_MS) {
    next_song(g);
  }
}

// ---------------------------------------------------------------- the exams

static void rainbow(const char* rel, float tw, float x, float y, float w, float h, double sec) {
  const float period = tw * 0.5f, phase = period - (float)fmod(sec * (period * 60.0 / 80.0), period);
  sel_uv(rel, phase / tw, 0, (phase + w) / tw, 1, x, y, w, h, WHITE);
}

static void draw_row(const OtpvGame* g, const DanExam* e, const DanView* v, float y) {
  static const char* const ICON[8] = {"exam_gauge", "exam_judgeperfect", "exam_judgegood", "exam_judgebad", "exam_hit", "exam_score", "exam_combo", "exam_roll"};
  static const char* const BAR[2][4] = {{INFO "exam_red.png", INFO "exam_gold.png", INFO "exam_down80.png", INFO "exam_max.png"},
                                        {INFO "exam_sub_red.png", INFO "exam_sub_gold.png", INFO "exam_sub_down80.png", INFO "exam_sub_max.png"}};
  const DanScenes* d = g->dan;
  const int all = !e->per_song;
  const double sec = g->time_sec;
  char path[96], text[96];
#define BAR_OF(state) ((state) == DAN_BAR_UP_50 ? 0 : (state) == DAN_BAR_UP_80 ? 1 : (state) == DAN_BAR_DOWN_80 ? 2 : 3)
  sel_tex(INFO "exam_bg.png", 120, 553 + y, 1560, 160, WHITE);
  snprintf(path, sizeof path, INFO "exam_badge/%d.png", all ? 0 : 1 + (d->song < 2 ? d->song : 2));
  sel_tex(path, 150, 615 + y, 240, 64, WHITE);
  if (all) sel_tex(INFO "exam_frame_back_all.png", 507, 569 + y, 1008, 128, WHITE);
  else sel_tex(INFO "exam_overlay_1.png", 509, 569 + y, 680, 128, WHITE);
  const float full = all ? 972 : 648, w = v->failed ? full : full * v->progress;
  if (v->failed) sel_tex(INFO "exam_fail.png", 525, 590 + y, w, 86, WHITE);
  else if (w > 0.01f && v->bar == DAN_BAR_MAX) rainbow(all ? INFO "exam_rainbow_all.png" : INFO "exam_rainbow.png", all ? 1944 : 1312, 525, 590 + y, w, 86, sec);
  else if (w > 0.01f && v->bar != DAN_BAR_EMPTY) sel_tex(BAR[0][BAR_OF(v->bar)], 525, 590 + y, w, 86, WHITE);
  if (all) sel_tex(INFO "exam_frame_front_all.png", 507, 569 + y, 1008, 128, WHITE);
  else sel_tex(INFO "exam_overlay_2.png", 509, 569 + y, 680, 128, WHITE);
  snprintf(path, sizeof path, INFO "%s.png", ICON[e->type]);
  sel_tex(path, 142, 564 + y, 364, 36, WHITE);
  if (v->has_border) dan_caption(e, v->red, text, sizeof text);
  else snprintf(text, sizeof text, "―");
  dan_text(504, 2, 617 + y, DAN_TEXT_TOP, 36, 300, WHITE, text);
  if (!v->failed && v->has_border) {
    snprintf(text, sizeof text, "%d", v->counter);
    dan_digits(INFO "value_counter/", text, 528, 577 + y, 56, 80, 88, WHITE);
  }
  if (v->failed) sel_tex(INFO "exam_failed.png", 669, 585 + y, 360, 96, WHITE);
  for (int j = 0; j < 2 && !all; ++j) {  // the songs before
    const float at = y + 50 * (float)j;
    DanBorder border;
    sel_tex(INFO "exam_sub_bg.png", 1216, 580 + at, 288, 56, WHITE);
    if (j >= d->song || !dan_border(e, j, &border)) continue;
    sel_tex(INFO "exam_sub_track.png", 1251, 580 + at, 256, 56, WHITE);
    const float sub = 234 * v->song_progress[j];
    if (sub > 0.01f && v->song_bar[j] == DAN_BAR_MAX) rainbow(INFO "exam_sub_rainbow.png", 468, 1262, 592 + at, sub, 32, sec);
    else if (sub > 0.01f && v->song_bar[j] != DAN_BAR_EMPTY) sel_tex(BAR[1][BAR_OF(v->song_bar[j])], 1262, 592 + at, sub, 32, WHITE);
    sel_tex(INFO "exam_sub_front.png", 1251, 580 + at, 256, 56, WHITE);
    snprintf(path, sizeof path, INFO "exam_sub_chip/%d.png", j);
    sel_tex(path, 1216, 588 + at, 40, 40, WHITE);
    const int n = snprintf(text, sizeof text, "%d", v->song_counter[j]);
    dan_digits(INFO "exam_sub_counter/", text, 1478 - 20 * (float)n, 588 + at, 20, 32, 40, WHITE);
  }
#undef BAR_OF
}

void dan_draw_exams(const OtpvGame* g) {
  const DanScenes* d = g->dan;
  const DanCourse* c = d->course;
  char path[64];
  sel_tex(INFO "info_background.png", 0, 540, 1920, 540, WHITE);
  for (int i = 0, row = 0; i < c->exam_count && row < 3; ++i) {
    if (c->exams[i].type == DAN_GAUGE) continue;
    DanView v;
    dan_view(&d->progress, i, !g->ending_active, &v);
    draw_row(g, &c->exams[i], &v, 159 * (float)row++);
  }
  snprintf(path, sizeof path, INFO "frame/%d.png", c->color < 0 ? 0 : c->color > 6 ? 6 : c->color);
  sel_tex(path, 1700, 560, 200, 400, WHITE);
  sel_text_fit(1800, 764, 36, 200, WHITE, 1, c->title);
}

// DanPlayScene.ShowCourse: where the gauge has to come to.
void dan_draw_gauge_border(const OtpvGame* g) {
  const DanCourse* c = g->dan->course;
  const int cell = dan_border_cell(g);
  if (!cell) return;
  const float x = 738 + 21 * (float)cell - 10.5f - 1, plate = fmaxf(0, floorf(x - 586 + 24 + 0.5f));
  char text[96] = "";
  sel_tex(INFO "gauge_border_plate.png", plate, 176, 586, 60, WHITE);
  sel_text_c(plate + 150, 196, 26, WHITE, 1, tr("魂槽"));
  for (int i = c->exam_count - 1; i >= 0; --i)
    if (c->exams[i].type == DAN_GAUGE) dan_caption(&c->exams[i], c->exams[i].course.red, text, sizeof text);
  dan_text(plate + 532, 2, 198, DAN_TEXT_MIDDLE, 36, 224, WHITE, text);
  sel_tex(INFO "gauge_border_cell.png", floorf(x - 14 + 0.5f), 235, 28, 61, WHITE);
}

// DanPlayScene.ShowBetween: the song's name on the lane, and the doors that close over it and part again. The
// lane's cover, drawn after them, hides what goes past its edge.
void dan_draw_doors(const OtpvGame* g) {
  static const char DOOR[] = "game/lane/dan_between_fusuma.png";
  const DanScenes* d = g->dan;
  if (d->doors_ms < 0 || d->doors_ms >= DAN_BETWEEN_MS) return;
  const DanSong* s = &d->course->songs[d->song];
  sel_text_fit(1209, 276 + 93, 54, 1300, WHITE, 1, s->hidden ? "？？？" : s->song.title);
  if (!s->hidden) sel_text_fit(1209, 276 + 172, 30, 1300, WHITE, 1, visible_subtitle(s->song.subtitle));
  const float f = (float)fmin(366, 2 + d->doors_ms * 0.06), door = lumen_sample(&otpv_dan_fusuma_tx, f + 3, 1071);
  // 208 high from 7 above the 195 rows it shows in
  const float top = 7.0f / 208, bottom = 202.0f / 208;
  sel_uv(DOOR, 0, top, 1, bottom, 849 + door, 288, 720, 195, WHITE);
  sel_uv(DOOR, 1, top, 0, bottom, 849 - door, 288, 720, 195, WHITE);
}

// EndingView.BeginDan: 合格, a character after another and then the word, in place of the clip's own.
void dan_draw_ending_text(const OtpvGame* g) {
  static const float HOP[20][2] = {{4.25f, .19f}, {8.05f, .36f}, {11.4f, .51f}, {14.35f, .64f}, {16.8f, .75f}, {18.85f, .84f}, {20.4f, .91f},
                                   {21.55f, .96f}, {22.2f, .99f}, {22.5f, 1}, {22.2f, 1}, {21.6f, 1}, {20.4f, 1}, {18.85f, 1},
                                   {16.3667f, 1}, {13.8833f, 1}, {11.4f, 1}, {7.6f, 1}, {3.8f, 1}, {0, 1}};
  if (!g->ending_active || g->seats[0].ending_crown != 1) return;
  const float f = g->ending_t * 60, cx = 1209, cy = 385.5f, s = 1.15f;
  if (f < 78) {
    for (int i = 0; i < 2; ++i) {
      const float k = f - 26 - 3 * (float)i;
      if (k < 0) continue;
      const int n = (int)fminf(k, 19), m = n < 19 ? n + 1 : 19;
      const float u = k >= 19 ? 0 : k - (float)n;
      const float up = HOP[n][0] + (HOP[m][0] - HOP[n][0]) * u, a = HOP[n][1] + (HOP[m][1] - HOP[n][1]) * u;
      sel_tex(i ? "game/ending/dan_pass_1.png" : "game/ending/dan_pass_0.png", cx + (i ? 66 : -66) * s - 72 * s, cy - up - 72 * s,
              144 * s, 144 * s, white_a(a));
    }
  } else {
    sel_tex("game/ending/dan_pass.png", cx - 150 * s, cy - 72 * s, 300 * s, 144 * s, WHITE);
  }
  const float flash = f < 66 || f >= 89 ? 0 : f < 78 ? (f - 66) / 12 : (89 - f) / 11;
  if (flash > 0) sel_tex("game/ending/dan_pass_white.png", cx - 150 * s, cy - 72 * s, 300 * s, 144 * s, white_a(flash));
}
