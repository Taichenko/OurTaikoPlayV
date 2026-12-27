// Result.Dan (DanResultScene.cs): the songs played, the totals with every exam's bar and the stamp, and for a
// rank passed for the first time its celebration.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "don3d.h"
#include "draw.h"
#include "game_parts.h"
#include "online.h"
#include "plate.h"
#include "skin.h"
#include "stage.h"

#define FRAME_MS (1000.0 / 60.0)
#define LOCK_MS 500.0
#define SHOGO_MS 3000.0
#define UNIT_MS 25.0  // DanResultFlow.GaugeUnitMs
#define MOST_EXAMS 4
#define ART "dan_result/"
#define INFO ART "result_info/"
#define EXAM ART "exam_info/"
#define SOUL ART "tamashii/"

enum { CUE_COUNT = 1, CUE_SOUL = 2, CUE_STAMP = 4, CUE_VOICE = 8, CUE_ADVANCE = 16, CUE_SHOGO = 32, CUE_CONGRATS = 64 };

static float clamp01(double v) { return v < 0 ? 0 : v > 1 ? 1 : (float)v; }

// ---------------------------------------------------------------- what is kept of the attempt

static OtpvSongEntry* in_library(OtpvGame* g, const OtpvSongEntry* s) {
  for (int i = 0; i < g->song_count; ++i) {
    OtpvSongEntry* o = &g->songs[i];
    if (o->server == s->server && (s->server ? !strcmp(o->online_id, s->online_id) : !strcmp(o->tja_path, s->tja_path) && o->builtin_idx == s->builtin_idx)) return o;
  }
  return NULL;
}

static void keep(OtpvGame* g) {
  DanScenes* d = g->dan;
  const DanCourse* c = d->course;
  d->best = d->recorded ? dan_save(g->dan_path[0] ? g->dan_path : NULL, &d->progress, d->verdict, d->gauge_points)
                        : dan_best(g->dan_path[0] ? g->dan_path : NULL, c);
  if (!d->recorded) return;
  const OtpvSongEntry* songs[DAN_SONGS];
  OnlinePlay plays[DAN_SONGS];
  for (int i = 0; i < d->result_count; ++i) {
    songs[i] = &c->songs[i].song;
    plays[i] = d->results[i].play;
  }
  int all_online = 1;
  for (int i = 0; i < d->result_count; ++i) all_online &= songs[i]->server != 0;
  const int together = c->server && all_online && online_submit_dan(c->server, c->id, d->verdict, d->result_count, songs, plays);
  for (int i = 0; i < d->result_count; ++i) {
    const DanSongResult* r = &d->results[i];
    if (songs[i]->server && !together) online_submit(songs[i], &plays[i]);
    if (songs[i]->server && online_has_bests()) continue;
    OtpvSongEntry* known = in_library(g, songs[i]);
    memcpy(g->saved_counts, r->counts, sizeof g->saved_counts);
    if (known) note_best(g, known);
    emit(g, OTPV_ACT_SAVE_SCORE, NULL, 0, known ? known : &d->course->songs[i].song, c->songs[i].slot, r->score, r->crown, r->rank);
  }
}

static int reached(const DanScenes* d) { return d->result_count < 1 ? 1 : d->result_count > 3 ? 3 : d->result_count; }
static int exams(const DanScenes* d) { return d->course->exam_count < MOST_EXAMS ? d->course->exam_count : MOST_EXAMS; }

void dan_enter_result(OtpvGame* g) {
  DanScenes* d = g->dan;
  emit(g, OTPV_ACT_STOP_SONG, NULL, 0, NULL, 0, 0, 0, 0);
  stage_shutdown();
  g->ending_active = 0;
  g->screen = OTPV_SCREEN_DAN_RESULT;
  d->recorded = !d->auto_used;
  d->total = dan_total(&d->progress);
  keep(g);
  for (int i = 0; i < DAN_SONGS; ++i) free_play(&d->results[i].play);

  const DanCourse* c = d->course;
  const int totals[7] = {d->total.good, d->total.ok, d->total.bad, d->total.rolls, d->total.max_combo,
                         d->total.good + d->total.ok + d->total.bad + d->total.rolls, d->total.score};
  DanResult* r = &d->result;
  memset(r, 0, sizeof *r);
  for (int i = 0; i < 7; ++i) {
    const int n = snprintf(d->total_text[i], sizeof d->total_text[i], "%d", totals[i]);
    if (n > r->digits) r->digits = n;
  }
  r->songs = c->song_count;
  r->rows = exams(d);
  r->gauge_row = -1;
  for (int i = r->rows - 1; i >= 0; --i) {
    dan_view(&d->progress, i, 0, &d->views[i]);
    if (c->exams[i].type == DAN_GAUGE) r->gauge_row = i;
  }
  for (int i = 0; i < r->rows; ++i) {
    if (i == r->gauge_row) continue;
    // a song without a border of its own does not count
    DanView v = d->views[i];
    int bordered = 0;
    for (int j = 0; j < reached(d) && c->exams[i].per_song; ++j) {
      DanBorder border;
      if (dan_border(&c->exams[i], j, &border)) ++bordered;
      else v.song_progress[j] = c->exams[i].less ? 1 : 0;
    }
    r->travel[i] = c->exams[i].per_song && !bordered ? 0 : dan_travel(&c->exams[i], &v, reached(d));
  }
  if (r->gauge_row >= 0) {
    const int value = dan_value(&d->progress, &c->exams[r->gauge_row], -1);
    r->gauge_value = value < 0 ? 0 : value > 100 ? 100 : value;
  }
  r->celebrates = d->recorded && d->verdict > 0 && (!d->best.attempts || d->verdict > d->best.verdict);
  r->congratulates = r->celebrates && c->rank >= 0 && c->rank == d->rank_max && d->best.verdict < 1;
  d->result_ms = 0;
  d->result_started = 0;
  d->plates_heard = 0;
  d->cues = d->judged = d->filled = 0;
  d->left = 0;
  skin_evict("game/");
}

// ---------------------------------------------------------------- the flow

static void rank_clip(const DanScenes* d, const char* phase) {
  const int rank = d->course->rank - 6;
  char clip[40];
  if (rank < 0 || rank > 18) return;
  if (rank < 5) snprintf(clip, sizeof clip, "%dkyuu/%s", 5 - rank, phase);
  else snprintf(clip, sizeof clip, "%ddan/%s", rank - 4, phase);
  plate_play_rank(clip);
}

static void leave(OtpvGame* g) {
  if (g->dan->left) return;
  dan_result_leave(&g->dan->result);
  g->dan->left = 1;
  switch_scene(g, OTPV_SCREEN_DAN_SELECT);
}

static void hit(OtpvGame* g) {
  DanScenes* d = g->dan;
  if (!d->result_started || d->left) return;
  DanResult* r = &d->result;
  const DanResultPhase before = r->phase;
  const double since = d->result_ms - r->changed_at;
  if (!dan_result_hit(r, d->result_ms)) {
    if (since >= LOCK_MS && before != DAN_RESULT_CONGRATS && before != DAN_RESULT_LEFT) sfx(g, OTPV_ACT_SFX_OK);
    return;
  }
  sfx(g, OTPV_ACT_SFX_OK);
  if (before == DAN_RESULT_SONGS) d->plates_heard = r->songs;
  if (before == DAN_RESULT_SONGS && r->phase == DAN_RESULT_TOTALS) sfx(g, OTPV_ACT_SFX_DAN_TOTAL_INTRO);
  if (before == DAN_RESULT_TOTALS && r->phase == DAN_RESULT_CELEBRATING) rank_clip(d, "rankup_start");
  if (before == DAN_RESULT_CELEBRATING) rank_clip(d, "rankup_end");
  if (r->phase == DAN_RESULT_LEFT) leave(g);
}

static void cue(OtpvGame* g, unsigned which, int due, OtpvActionType sound) {
  if (!due || (g->dan->cues & which)) return;
  g->dan->cues |= which;
  sfx(g, sound);
}

static void sounds(OtpvGame* g) {
  DanScenes* d = g->dan;
  const DanResult* r = &d->result;
  const double now = d->result_ms;
  if (r->phase == DAN_RESULT_CONGRATS) {
    if (!(d->cues & CUE_CONGRATS)) sfx(g, OTPV_ACT_SFX_VOICE_DAN_GLAD);
    cue(g, CUE_CONGRATS, 1, OTPV_ACT_SFX_DAN_POPUP);
    return;
  }
  if (r->phase == DAN_RESULT_CELEBRATING) {
    if (!(d->cues & CUE_ADVANCE)) sfx(g, OTPV_ACT_SFX_VOICE_DAN_ADVANCE);
    cue(g, CUE_ADVANCE, 1, OTPV_ACT_SFX_DAN_ADVANCE_INTRO);
    cue(g, CUE_SHOGO, now - r->celebrated_at >= SHOGO_MS, OTPV_ACT_SFX_DAN_ADVANCE_SHOGO);
    return;
  }
  if (r->phase == DAN_RESULT_SONGS) {
    for (int i = 0; i < r->songs; ++i)
      if (dan_result_songs_time(r, now) >= dan_result_land(i) && i >= d->plates_heard) {
        d->plates_heard = i + 1;
        sfx(g, OTPV_ACT_SFX_DAN_PARTIAL_PLATE);
      }
    return;
  }
  if (r->phase != DAN_RESULT_TOTALS) return;
  const double on = dan_result_page_time(r, now);
  cue(g, CUE_COUNT, on >= r->totals_start && !r->skipped, OTPV_ACT_SFX_DAN_COUNT_UP);
  cue(g, CUE_SOUL, r->gauge_row >= 0 && r->gauge_value >= 100 && on >= r->totals_start + r->gauge_value * UNIT_MS, OTPV_ACT_SFX_DAN_ACHIEVE_SOUL);
  for (int i = 0; i < r->rows; ++i) {
    if (i == r->gauge_row || r->skipped) continue;
    if (!(d->filled >> i & 1) && on >= r->row[i].fill && r->row[i].fill_ms > 0) {
      d->filled |= 1u << i;
      sfx(g, d->course->exams[i].less ? OTPV_ACT_SFX_DAN_GAUGE_DOWN : OTPV_ACT_SFX_DAN_GAUGE_UP);
    }
    if (!(d->judged >> i & 1) && on >= r->row[i].number) {
      d->judged |= 1u << i;
      sfx(g, OTPV_ACT_SFX_DAN_GAUGE_JUDGEMENT);
    }
  }
  cue(g, CUE_STAMP, on >= r->stamp_at, d->verdict == 0 ? OTPV_ACT_SFX_DAN_STAMP_FAIL : d->verdict <= 3 ? OTPV_ACT_SFX_DAN_STAMP_CLEAR : OTPV_ACT_SFX_DAN_STAMP_GOLD);
  if (d->verdict > 0 && on >= r->voice_at && !(d->cues & CUE_VOICE)) sfx(g, OTPV_ACT_SFX_DAN_ATMOS);
  cue(g, CUE_VOICE, on >= r->voice_at, d->verdict == 0 ? OTPV_ACT_SFX_VOICE_DAN_FAIL : d->verdict <= 3 ? OTPV_ACT_SFX_VOICE_DAN_CLEAR : OTPV_ACT_SFX_VOICE_DAN_GOLD);
}

void dan_update_result(OtpvGame* g, float dt_sec, uint32_t pressed) {
  DanScenes* d = g->dan;
  d->result_ms += dt_sec * 1000.0;
  if (d->left || g->cover) return;
  if (!d->result_started) {
    d->result_started = 1;
    dan_result_start(&d->result, d->result_ms);
    sfx(g, OTPV_ACT_SFX_VOICE_DAN_ANNOUNCE);
    sfx(g, OTPV_ACT_SFX_DAN_PARTIAL_INTRO);
  }
  if (pressed & (OTPV_BTN_CROSS | OTPV_BTN_START)) leave(g);
  else if (pressed & OTPV_BTN_CIRCLE) hit(g);
  if (d->left) return;
  if (dan_result_update(&d->result, d->result_ms)) leave(g);
  else sounds(g);
}

void dan_tap_result(OtpvGame* g, int x, int y) {
  (void)x;
  (void)y;
  hit(g);
}

// ---------------------------------------------------------------- drawing

static void numbered(const char* folder, int n, float x, float y, float w, float h, uint32_t tint) {
  char path[96];
  snprintf(path, sizeof path, "%s%d.png", folder, n);
  sel_tex(path, x, y, w, h, tint);
}

// The last digit's left edge at `right`; those still rolling show what they roll past.
static void digits_right(const char* folder, const char* text, float right, float y, float pitch, float w, float h, double roll, uint32_t tint) {
  const int n = (int)strlen(text);
  for (int k = 0; k < n; ++k) {
    const int digit = dan_roll_digit(text[k] - '0', n - 1 - k, roll);
    if (digit >= 0) numbered(folder, digit, right - (float)(n - 1 - k) * pitch, y, w, h, tint);
  }
}

static uint32_t dimmed(int reached) { return reached ? WHITE : OTPV_RGBA(255, 255, 255, 115); }

static void draw_song(const DanScenes* d, int i, float x, float y) {
  static const char* const LABEL[4] = {INFO "good/0.png", INFO "ok/0.png", INFO "bad/0.png", INFO "drumroll/0.png"};
  const DanSong* s = &d->course->songs[i];
  const int played = i < d->result_count, frame = (s->song.genre_frame > 8 ? 8 : s->song.genre_frame) - 1;
  const uint32_t tint = dimmed(played);
  numbered(ART "background/genre_banner/", frame < 0 ? 0 : frame, 380 + x, 148 + y, 1440, 276, tint);
  dan_text(632 + x, 0, 192.5f + y, DAN_TEXT_TOP, 40, 1126, WHITE, s->hidden && !played && d->best.arrival <= i ? "？？？？？？" : s->song.title);
  numbered(INFO "song_num/", i > 2 ? 2 : i, 424 + x, 191 + y, 88, 88, tint);
  numbered(INFO "difficulty/", s->course < 0 ? 0 : s->course > 4 ? 4 : s->course, 526 + x, 191 + y, 80, 56, tint);
  sel_tex(INFO "diff_star.png", 526 + x, 239 + y, 44, 32, tint);
  char text[16];
  const int level = (int)s->song.courses[s->slot].level;
  if (level > 0) {
    const int n = snprintf(text, sizeof text, "%d", level);
    dan_digits(INFO "diff_num/", text, 563 - 9 * (float)(n - 1) + x, 241 + y, 16, 36, 36, WHITE);
  }
  for (int k = 0; k < 4; ++k) {
    const float at = 317 * (float)k + x;
    sel_tex(LABEL[k], 516 + at, 303 + y, 320, 64, tint);
    if (!played) continue;
    snprintf(text, sizeof text, "%d", d->results[i].counts[k]);
    digits_right(INFO "counter/", text, 789 + at, 311 + y, 28, 40, 48, -1, WHITE);
  }
  if (!played) sel_tex(INFO "unreached_ja.png", 1252 + x, 171 + y, 400, 128, WHITE);
}

static void draw_gauge(const DanScenes* d, int i, double on, float y, uint32_t tint) {
  const DanResult* r = &d->result;
  const int border = d->course->exams[i].course.red;
  int landed;
  const int value = dan_result_gauge(r, on, &landed), cells = value / 2 < 50 ? value / 2 : 50;
  const int clear = value >= border && border > 0, full = r->gauge_value >= 100;
  sel_tex(SOUL "base.png", 514, 373 + y, 1264, 104, tint);
  if (border / 2 > 0) sel_tex(SOUL "norma.png", 563, 421 + y, 21 * (float)(border / 2), 40, tint);
  if (cells > 0) sel_tex(clear ? SOUL "fill_clear.png" : SOUL "fill_1p.png", 563, 421 + y, 21 * (float)cells, 40, tint);
  sel_tex(SOUL "overlay.png", 546, 421 + y, 1080, 48, tint);
  if (r->skipped || on >= r->row[i].number) {
    char text[8], folder[48];
    const char* const set = full ? "max" : clear ? "clear" : "noclear";
    const int n = snprintf(text, sizeof text, "%d", r->gauge_value) + 1;
    const float first = 822 - (float)(n - 1) * 0.5f * 34;
    snprintf(folder, sizeof folder, SOUL "num_%s/", set);
    dan_digits(folder, text, first, 354 + y, 34, 56, 64, tint);
    snprintf(folder, sizeof folder, SOUL "pct_%s.png", set);
    sel_tex(folder, first + (float)(n - 1) * 34, 354 + y, 56, 64, tint);
  }
  const int fever = full && landed;
  const double f = 20 + fmax(0, on - (r->skipped ? 0 : r->totals_start + r->gauge_value * UNIT_MS)) / FRAME_MS;
  const int tick = fmod(floor((f - 29) / 2), 2) == 0;
  if (fever) numbered(SOUL "flame/", f < 29 ? 0 : (int)floor((f - 29) / 3) % 8, 1575, 254 + y, 256, 257, with_alpha(tint, clamp01((f - 20) / 4)));
  sel_tex((fever ? !(f >= 29 && tick) : clear && landed) ? SOUL "tamashii_lit.png" : SOUL "tamashii_dark.png", 1616, 381 + y, 88, 88, tint);
  if (fever && f >= 24 && (f < 29 || tick)) sel_tex(SOUL "fever_glow.png", 1616, 381 + y, 88, 88, with_alpha(tint, 0.6f));
  sel_tex(SOUL "marker.png", 533 + 21 * (float)(border / 2), 409 + y, 32, 64, tint);
  char caption[96];
  dan_caption(&d->course->exams[i], border, caption, sizeof caption);
  dan_text(498 + 21 * (float)(border / 2) + 52, 1, 460 + y, DAN_TEXT_TOP, 25, 1000, tint, caption);
}

static void draw_bar(int song, DanBar state, float x, float y, float w, double sec, uint32_t tint) {
  static const char* const BAR[2][4] = {{EXAM "exam_red.png", EXAM "exam_gold.png", EXAM "exam_down80.png", EXAM "exam_max.png"},
                                        {EXAM "exam_sub_red.png", EXAM "exam_sub_gold.png", EXAM "exam_sub_down80.png", EXAM "exam_sub_max.png"}};
  if (w <= 0.01f || state == DAN_BAR_EMPTY) return;
  if (state == DAN_BAR_MAX) {
    const float tw = song ? 648 : 1944, period = tw * 0.5f, phase = period - (float)fmod(sec * (period * 60.0 / 80.0), period);
    sel_uv(song ? EXAM "exam_sub_rainbow.png" : EXAM "exam_rainbow.png", phase / tw, 0, (phase + w) / tw, 1, x, song ? y : y - 2, w, song ? 42 : 86, tint);
    return;
  }
  sel_tex(BAR[song][state == DAN_BAR_UP_50 ? 0 : state == DAN_BAR_UP_80 ? 1 : state == DAN_BAR_DOWN_80 ? 2 : 3], x, y, w, song ? 42 : 82, tint);
}

static void draw_exam(const OtpvGame* g, int i, double on, uint32_t tint) {
  static const char* const ICON[8] = {"exam_gauge", "exam_judgeperfect", "exam_judgegood", "exam_judgebad", "exam_hit", "exam_score", "exam_combo", "exam_roll"};
  const DanScenes* d = g->dan;
  const DanResult* r = &d->result;
  const DanExam* e = &d->course->exams[i];
  const DanView* v = &d->views[i];
  const float y = 154 * (float)i;
  char text[96];
  if (i != r->gauge_row && !r->skipped && on < r->row[i].land) return;
  sel_tex(EXAM "exam_bg.png", 396, 345 + y, 1408, 160, tint);
  const double share = dan_result_share(r, i, on);
  const int numbers = r->skipped || on >= r->row[i].number;
  if (i == r->gauge_row) {
    draw_gauge(d, i, on, y, tint);
  } else if (!e->per_song) {
    const double p = dan_fill_progress(e, v->progress, share);
    sel_tex(EXAM "exam_badge/0.png", 420, 412 + y, 240, 64, tint);
    sel_tex(EXAM "exam_overlay_1.png", 783, 366 + y, 1008, 128, tint);
    draw_bar(0, share < 1 ? dan_fill_bar(p) : v->bar, 801, 389 + y, (float)(972 * p), g->time_sec, tint);
    dan_caption(e, v->red, text, sizeof text);
    dan_text(776, 2, 416 + y, DAN_TEXT_TOP, 36, 290, tint, text);
    sel_tex(EXAM "exam_overlay_2.png", 783, 366 + y, 1008, 128, tint);
    snprintf(text, sizeof text, "%d", v->counter);
    if (numbers) dan_digits(share >= 1 && v->bar == DAN_BAR_MAX ? EXAM "value_counter_max/" : EXAM "value_counter/", text, 807, 346 + y, 52, 80, 96, tint);
  } else {
    for (int j = 0; j < reached(d); ++j) {
      const float x = 465 * (float)j;
      DanBorder border;
      const int has = dan_border(e, j, &border);
      const double p = has ? dan_fill_progress(e, v->song_progress[j], share) : 0;
      numbered(EXAM "exam_badge/", j + 1 > 3 ? 3 : j + 1, 420 + x, 412 + y, 240, 64, tint);
      sel_tex(EXAM "exam_sub_bg.png", 513 + x, 412 + y, 344, 64, tint);
      draw_bar(1, !has ? DAN_BAR_EMPTY : share < 1 ? dan_fill_bar(p) : v->song_bar[j], 523 + x, 423 + y, (float)(324 * p), g->time_sec, tint);
      sel_tex(EXAM "exam_sub_front.png", 513 + x, 412 + y, 344, 64, tint);
      if (has) dan_caption(e, border.red, text, sizeof text);
      else snprintf(text, sizeof text, "―");
      dan_text(852 + x, 2, 466 + y, DAN_TEXT_TOP, 20, 1000, tint, text);
      snprintf(text, sizeof text, "%d", v->song_counter[j]);
      if (has && numbers) dan_digits(share >= 1 && v->song_bar[j] == DAN_BAR_MAX ? EXAM "exam_sub_counter_max/" : EXAM "exam_sub_counter/", text, 527 + x, 398 + y, 27, 40, 48, tint);
    }
  }
  snprintf(text, sizeof text, EXAM "%s.png", ICON[e->type]);
  sel_tex(text, 501, 355 + y, 300, 44, tint);
}

static void draw_best(const DanScenes* d, double on, uint32_t tint) {
  const DanResult* r = &d->result;
  if (!d->recorded || !d->best.attempts || d->verdict <= 0 || d->verdict < d->best.verdict || d->total.score <= d->best.score) return;
  if (!r->skipped && on < r->totals_start) return;
  const double f = r->skipped ? 52 : fmin(52, 5 + fmax(0, on - r->totals_start) / FRAME_MS);
  float up, alpha;
  char text[16];
  dan_best_pill(f, &up, &alpha);
  const float x = 459, y = 130 - up;
  sel_tex(ART "bestscore/pill.png", x, y, 448, 64, with_alpha(tint, alpha));
  snprintf(text, sizeof text, "%d", d->total.score - d->best.score);
  digits_right(ART "bestscore/num/", text, x + 385, y + 17, 14.17f, 16, 24, -1, with_alpha(tint, clamp01((f - 18) / 3)));
  if (f < 23 || f >= 34) return;
  const float u = (float)((f - 23) / 11), s = 1 + 0.6f * u;
  sel_tex(ART "bestscore/glow.png", x + 224 - 223 * s, y + 30.5f - 36.5f * s, 446 * s, 73 * s, with_alpha(tint, 1 - u));
}

static void draw_totals(const OtpvGame* g, double on) {
  static const float RIGHT[6] = {1229, 1229, 1229, 1683, 1683, 1683}, TOP[6] = {154, 216, 278, 154, 216, 278};
  static const char* const STAMP[7] = {"fail", "red_clear", "red_clear_02", "red_clear_03", "gold_clear", "gold_clear_02", "gold_clear_03"};
  const DanScenes* d = g->dan;
  const DanResult* r = &d->result;
  const uint32_t tint = white_a(clamp01(on / DAN_PAGE_FADE_MS));
  sel_tex(ART "background/result_2_bg.png", 320, 68, 1560, 968, tint);
  sel_tex(INFO "score_box.png", 460, 136, 440, 152, tint);
  if (r->skipped || on >= r->totals_start) {
    const double roll = dan_result_roll(r, on);
    digits_right(INFO "score_counter/", d->total_text[6], 782, 179, 46, 72, 96, roll, tint);
    for (int k = 0; k < 6; ++k) digits_right(INFO "counter/", d->total_text[k], RIGHT[k], TOP[k], 28, 40, 48, roll, tint);
  }
  for (int i = 0; i < r->rows; ++i) draw_exam(g, i, on, tint);
  if (on >= r->stamp_at) {
    char path[64];
    snprintf(path, sizeof path, EXAM "%s.png", STAMP[d->verdict]);
    if (d->verdict > 0) sel_tex(path, 7, 396, 382, 334, tint);
    else sel_tex(path, 10, 476, 391, 268, tint);
  }
  draw_best(d, on, tint);
}

static void draw_celebration(const OtpvGame* g, int congrats) {
  const DanScenes* d = g->dan;
  const DanResult* r = &d->result;
  const int v = d->verdict;
  sel_tex(v == 2 || v == 5 ? ART "shoudan/bg_g.png" : v == 3 || v == 6 ? ART "shoudan/bg_r.png" : ART "shoudan/bg_w.png", 0, 0, 1920, 1080, WHITE);
  if (congrats) {
    const double f = (d->result_ms - r->congrats_at) / FRAME_MS;
    sel_tex(ART "congrats/bg.png", 0, 194, 1920, 456, white_a(clamp01(f / 19)));
    sel_tex(d->course->rank == 24 ? ART "congrats/text_02/0.png" : ART "congrats/text_01/0.png", 288, 242, 1344, 360, white_a(clamp01((f - 20) / 14)));
    player_tag(g, 763, 912, 1);
    return;
  }
  static const float START[4] = {35, 35, 63, 63};
  const float f = (float)((d->result_ms - r->celebrated_at) / FRAME_MS);
  int glyph[4] = {-1, -1, 18, 19};
  dan_rank_glyphs(d->course->rank, glyph);
  const char* const folder = v > 3 ? ART "shoudan/text_gold/" : ART "shoudan/text_white/";
  for (int pass = 0; pass < 2; ++pass)
    for (int i = 0; i < 4; ++i) {
      if (glyph[i] < 0 || f < START[i]) continue;
      const float cx = 462 + 332 * (float)i, cy = 422, settled = START[i] + 7;
      float s = f < settled ? 1.5f - 0.5f * (f - START[i]) / 7 : 1, a = 1;
      if (pass) {  // the ghost that leaves it
        float u = -1, grow = 0;
        if (f >= settled && f < settled + 6) u = (f - settled) / 6, grow = 0.25f;
        else if (f >= 110 && f < 133) u = (f - 110) / 23, grow = 0.96f;
        if (u < 0) continue;
        s = 1 + grow * u;
        a = 1 - u;
      }
      numbered(folder, glyph[i], cx - 168 * s, cy - 180 * s, 336 * s, 360 * s, white_a(a));
    }
  player_tag(g, 763, 912, clamp01((f - 21) / 8));
}

void dan_draw_result(const OtpvGame* g) {
  const DanScenes* d = g->dan;
  const DanResult* r = &d->result;
  const DanCourse* c = d->course;
  const int congrats = d->result_started && r->congrats_at >= 0, celebrating = d->result_started && r->celebrated_at >= 0;
  if (congrats || celebrating) {
    draw_celebration(g, congrats);
    don3d_draw();
    return;
  }
  sel_tex(ART "background/dan_result_p1_bg.png", 0, 0, 1920, 1080, WHITE);
  sel_tex(ART "background/dan_result_p1_board.png", 340, 92, 1520, 920, WHITE);
  numbered(INFO "dan_emblem/", c->color < 0 ? 0 : c->color > 6 ? 6 : c->color, 64, 57, 280, 560, WHITE);
  dan_draw_vertical(204, 244, 200, 340, 120, 20, dan_line_pitch(c->title), WHITE, 1, c->title);
  sel_text_fit(204, 477, 52, 240, OTPV_RGB(0, 0, 0), 0, c->title);
  if (d->result_started) {
    const double t = dan_result_songs_time(r, d->result_ms), on = dan_result_page_time(r, d->result_ms);
    // The second page's board hides the plates once it is all there.
    for (int i = 0; i < c->song_count && on < DAN_PAGE_FADE_MS; ++i) {
      const double since = t - dan_result_land(i);
      if (since > 0) draw_song(d, i, (float)dan_result_slide(since), 276 * (float)i);
    }
    if (on >= 0) draw_totals(g, on);
  }
  player_tag(g, 23, 922, 1);
  don3d_draw();
  if (!d->recorded) {
    sel_tex(INFO "nosave.png", 1344, 22, 610, 70, WHITE);
    sel_text_fit(1649, 57, 24, 600, WHITE, 1, tr("本次挑战不会被记录"));
  }
}
