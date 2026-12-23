#include "game.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gfx.h"
#include "skin.h"
#include "stage.h"
#include "don3d.h"
#include "ending_clips.h"
#include "result_clips.h"
#include "rank_clips.h"
#include "play_clips.h"

static float lumen_sample(const OtpvLumen* c, float f, float def);  // defined with the result helpers

// Exact OurTaikoPlay Nijiiro design constants (1920x1080 scaled 0.5 -> 960x544)
#define LANE_TOP     140.0f
#define LANE_H       132.0f
#define LANE_LEFT    249.0f
#define LANE_BOT     (LANE_TOP + LANE_H)
#define JUDGE_X      309.0f
#define JUDGE_Y      (LANE_TOP + 58.0f)
#define TRAVEL_PX    651.0f
#define MEASURE_PX   720.0f

#define GAUGE_LEFT   369.0f
#define GAUGE_TOP    88.0f
#define GAUGE_CELLS  50
#define GAUGE_CELL_W 10.4f

// Exact judgment windows from OurTaikoPlay PlaySession (ms)
#define GOOD_MS 25.025
#define OK_MS   75.075
#define BAD_MS  108.442

// PlaySession.JudgeWindows.Standard: Easy/Normal judge on wider windows than Hard/Oni/Edit.
static void play_windows(const OtpvGame* g, double* good, double* ok, double* bad) {
  const int cid = g->chart.course_id;
  if (cid == 0 || cid == 1) {  // Easy / Normal
    *good = 41.7083358764648; *ok = 108.441665649414; *bad = 125.125;
  } else {
    *good = GOOD_MS; *ok = OK_MS; *bad = BAD_MS;
  }
}

#define LEAD_IN_MS -2200.0
#define END_HOLD_SEC 2.0

// Localized labels: Vita system PVF font renders CJK cleanly; host preview uses ASCII.
#ifdef __vita__
#define LBL_GOOD  "良"
#define LBL_OK    "可"
#define LBL_BAD   "不可"
#define LBL_COMBO "连击"
#define LBL_SOUL  "魂"
#define LBL_CLEAR "通关"
#else
#define LBL_GOOD  "GOOD"
#define LBL_OK    "OK"
#define LBL_BAD   "BAD"
#define LBL_COMBO "COMBO"
#define LBL_SOUL  "SOUL"
#define LBL_CLEAR "CLEAR"
#endif

static uint32_t genre_color(int idx) {
  static const uint32_t pal[8] = {
    OTPV_RGB(34, 178, 198),   // 0 Pop teal
    OTPV_RGB(238, 104, 146),  // 1 Anime pink
    OTPV_RGB(108, 178, 232),  // 2 Vocaloid sky
    OTPV_RGB(118, 192, 68),   // 3 Variety lime
    OTPV_RGB(218, 160, 42),   // 4 Classic gold
    OTPV_RGB(144, 100, 206),  // 5 Game purple
    OTPV_RGB(238, 190, 46),   // 6 Kids yellow
    OTPV_RGB(232, 78, 52),    // 7 Namco vermilion
  };
  return pal[idx & 7];
}

static uint32_t diff_color(int course_id) {
  switch (course_id) {
    case 0: return OTPV_RGB(232, 76, 52);   // Easy
    case 1: return OTPV_RGB(118, 188, 56);  // Normal
    case 2: return OTPV_RGB(228, 158, 36);  // Hard
    case 3: return OTPV_RGB(212, 48, 122);  // Oni
    default: return OTPV_RGB(116, 72, 188); // Edit / Ura
  }
}

static const char* diff_short(int course_id) {
  switch (course_id) {
    case 0: return "EASY";
    case 1: return "NORMAL";
    case 2: return "HARD";
    case 3: return "ONI";
    default: return "URA";
  }
}

const char* game_rank_name(int rank) {
  switch (rank) {
    case 7: return "KIWAMI";
    case 6: return "PURPLE";
    case 5: return "PINK";
    case 4: return "GOLD";
    case 3: return "SILVER";
    case 2: return "BRONZE";
    case 1: return "WHITE";
    default: return "-";
  }
}

const char* game_crown_name(int crown) {
  switch (crown) {
    case 3: return "DONDERFUL";
    case 2: return "FULL COMBO";
    case 1: return "CLEAR";
    default: return "FAILED";
  }
}

static void emit(OtpvGame* g, OtpvActionType act, const char* ogg, double off,
                 OtpvSongEntry* song, int slot, int score, int crown, int rank) {
  if (g->cb.on_action) {
    g->cb.on_action(g->cb.user, act, ogg, off, song, slot, score, crown, rank);
  }
}

static void clamp_course(OtpvGame* g) {
  if (g->song_count <= 0) { g->sel_song = 0; g->sel_course = 0; return; }
  if (g->sel_song < 0) g->sel_song = g->song_count - 1;
  if (g->sel_song >= g->song_count) g->sel_song = 0;
  int nc = g->songs[g->sel_song].num_courses;
  if (nc <= 0) { g->sel_course = 0; return; }
  if (g->sel_course >= nc) g->sel_course = nc - 1;
  if (g->sel_course < 0) g->sel_course = 0;
}



// ScoreRankUtil.FromScore: the kiwami line (ShinuchiScoring.KiwamiThreshold) and the six rank
// lines as exact shares of it (50/60/70/80/90/95 %, no rounding).
static int score_rank_from_kiwami(int score, int kiwami) {
  if (kiwami <= 0) return 0;
  if (score >= kiwami) return 7;
  static const int pct[6] = {50, 60, 70, 80, 90, 95};
  for (int i = 5; i >= 0; --i)
    if ((long long)score * 100 >= (long long)kiwami * pct[i]) return i + 1;
  return 0;
}

// ShinuchiScoring.RollReserve: ceil(9 * floor(c * t) / 8) hits budgeted for t of drumroll; c is
// the course's hits a second (Easy 6, Normal 7.5, Hard 10, Oni/Edit 15).
static long long roll_reserve(double dur_ms, double rate) {
  if (!(dur_ms > 0.0)) return 0;
  double k = floor(dur_ms * 1000.0 * rate / 1000000.0);
  if (k < 0.0) k = 0.0;
  return (9LL * (long long)k + 7LL) / 8LL;
}

// SoulGauge.ApplyJudgment: percent rounds to five decimals (banker's rounding), clamped 0..100,
// and Points = round(percent * 100, 3). `gauge` is the 0..10000-point value.
static double gauge_apply(double gauge_points, double inc_percent) {
  double pct = gauge_points / 100.0;
  pct = rint((pct + inc_percent) * 100000.0) / 100000.0;
  if (pct < 0.0) pct = 0.0;
  if (pct > 100.0) pct = 100.0;
  return rint(pct * 100.0 * 1000.0) / 1000.0;
}

static int note_is_long(const OtpvNote* n) { return n->kind >= OTPV_NOTE_ROLL && n->kind <= OTPV_NOTE_KUSUDAMA; }
// The big hit effects and arc; a Kadon has them too (PlayerLane.OnJudged, SpawnArc).
static int note_is_big(int kind) {
  return kind == OTPV_NOTE_BIG_DON || kind == OTPV_NOTE_BIG_KA || kind == OTPV_NOTE_KADON;
}

static void start_song(OtpvGame* g) {
  if (g->song_count <= 0) return;
  skin_jacket(NULL);
  skin_evict("song_select/");
  skin_evict("select_nijiiro/");
  skin_evict("global/course_guide/");
  if (g->has_chart) {
    songlib_free_chart(&g->chart);
    g->has_chart = 0;
  }
  const OtpvSongEntry* s = &g->songs[g->sel_song];
  if (!songlib_load_chart(s, g->sel_course, &g->chart)) return;
  g->has_chart = 1;
  stage_use_picture(g->chart.background);

  // PlayOptions/ChartModifiers: あべこべ first, then 気まぐれ / でたらめ colour flips.
  // (ドロン and speed are applied in the renderer, as in OurTaikoPlay.)
  if (g->opt_inverse || g->opt_random) {
    for (int i = 0; i < g->chart.note_count; ++i) {
      OtpvNote* n = &g->chart.notes[i];
      if (n->kind < 1 || n->kind > 4) continue;
      if (g->opt_inverse) {
        if (n->kind == 1) n->kind = 2;
        else if (n->kind == 2) n->kind = 1;
        else if (n->kind == 3) n->kind = 4;
        else if (n->kind == 4) n->kind = 3;
      }
      if (g->opt_random) {
        unsigned h = (unsigned)i * 2654435761u ^ (unsigned)(g->sel_song + 1) * 40503u;
        h ^= h >> 16; h *= 2246822519u; h ^= h >> 13;
        float r = (float)(h & 0xFFFFu) / 65535.0f;
        float chance = (g->opt_random == 2) ? 0.5f : 0.3f;
        if (r < chance) {
          if (n->kind == 1) n->kind = 2;
          else if (n->kind == 2) n->kind = 1;
          else if (n->kind == 3) n->kind = 4;
          else if (n->kind == 4) n->kind = 3;
        }
      }
    }
    songlib_assign_moji(&g->chart);
  }

  g->screen = OTPV_SCREEN_PLAY;
  g->paused = 0;
  g->pause_sel = 0;
  g->intro_curtain = 0;
  g->intro_curtain_t = 0.0f;
  g->ending_active = 0;
  g->ending_t = 0.0f;
  g->ending_duration = 0.0f;
  g->ending_crown = 0;
  g->song_ms = LEAD_IN_MS + g->chart.offset_ms;
  g->end_timer = 0.0;
  g->last_beat_idx = -100;
  g->gogo_active = 0;
  g->cur_bpm = g->chart.bpm > 0 ? g->chart.bpm : 120.0;

  // ---- Core rules, taken from OurTaikoPlay's source rather than approximated ----------------
  // ShinuchiScoring.Of(chart) (TJAParser): c hits per second of drumroll by course; a roll's hit
  // budget ceil(9*floor(c*t)/8); balloons and kusudamas count min(BalloonHits, reserve(their
  // length)); A = 100*(B + H); 良 = max(10, 10*ceil((1e6 - A)/(10N))); 可 = 良/2 rounded down to
  // 10; kiwami line = max(1e6, N*良 + A). No judged notes: 良 = 1,000,000.
  int route_notes[3] = {0, 0, 0};  // ShinuchiScoring.RouteNotes
  {
    const int cid = g->chart.course_id;
    const double rate = cid == 0 ? 6.0 : cid == 1 ? 7.5 : cid == 2 ? 10.0 : 15.0;
    long long judgeable = 0, balloon_budget = 0;
    double roll_ms = 0.0;
    for (int i = 0; i < g->chart.note_count; ++i) {
      const OtpvNote* nt = &g->chart.notes[i];
      if (nt->kind == OTPV_NOTE_MINE || nt->kind == OTPV_NOTE_ADLIB) continue;  // ShinuchiScoring.IsJudgeable
      const int judged = !note_is_long(nt);
      if (judged)
        for (int r = 0; r < 3; ++r) route_notes[r] += branch_on_route(&g->chart, nt->branch, nt->route, r);
      // N, B and T count the common notes and each branch's Master route.
      if (!branch_on_route(&g->chart, nt->branch, nt->route, OTPV_ROUTE_MASTER)) continue;
      if (judged) { ++judgeable; continue; }
      const double dur = nt->end_ms - nt->time_ms;
      if (nt->kind == OTPV_NOTE_BALLOON || nt->kind == OTPV_NOTE_KUSUDAMA) {
        long long hits = nt->balloon_hits > 0 ? nt->balloon_hits : 0;
        long long cap = roll_reserve(dur, rate);
        balloon_budget += hits < cap ? hits : cap;
      } else if ((nt->kind == OTPV_NOTE_ROLL || nt->kind == OTPV_NOTE_BIG_ROLL) && dur > 0.0) {
        roll_ms += dur;
      }
    }
    const long long budget = (balloon_budget + roll_reserve(roll_ms, rate)) * 100LL;
    long long good = 1000000LL;
    if (judgeable > 0) {
      const long long num = 1000000LL - budget, den = 10LL * judgeable;
      const long long q = num >= 0 ? (num + den - 1) / den : num / den;  // ceil for any sign
      good = 10LL * q;
      if (good < 10) good = 10;
    }
    const long long ok = good / 2 / 10 * 10;
    long long kiwami = good * judgeable + budget;
    if (kiwami < 1000000LL) kiwami = 1000000LL;
    if (kiwami > 2147483647LL) kiwami = 2147483647LL;
    g->base_good_score = (int)good;
    g->base_ok_score = (int)ok;
    g->kiwami_threshold = (int)kiwami;
  }

  g->score = 0;
  g->score_pop = 0;
  g->score_pop_timer = 0.0f;
  g->combo = 0;
  g->max_combo = 0;
  g->miss_streak = 0;
  don3d_reset();
  g->good = 0;
  g->ok = 0;
  g->bad = 0;
  g->rolls = 0;
  g->gauge = 0.0;
  branch_reset(&g->branch, &g->chart);
  g->adlib_good = g->adlib_ok = g->mines = 0;
  g->kadon_waiting = -1;
  g->lane_route = g->lane_prev_route = OTPV_ROUTE_NORMAL;
  g->lane_animating = 0;
  g->lane_changed_ms = 0.0;
  g->play_rank = 0;
  g->play_rank_changed_ms = 0.0;
  for (int i = 0; i < 16; ++i) {
    g->trail_start_ms[i] = -1e12;
    g->score_adds[i].start_ms = -1e12;
    g->score_adds[i].points = 0;
  }
  g->trail_next = 0;
  g->score_add_next = 0;
  g->offset_sum = 0.0;
  g->offset_count = 0;
  g->hit_offset_count = 0;
  g->res_early = g->res_late = g->res_exact = 0;
  g->res_high_diff = 0;
  g->res_page = 0;
  g->res_page_t = 1.0f;

  // SoulGaugeRules.ForChart(course, level) + SoulGauge's increments (OpenTaiko CAct演奏ゲージ共通):
  // GaugeRate/DamageRate by stars (0..7 70.7% / .625; 8 70% / .625; 9+ 75% / 2.0), per-route
  // increments volume {1, .5, -damage} from 10000 / (N*GaugeRate/100) / 100, truncated to four
  // decimals (float, as MathF.Truncate in SoulGauge); N is the route's own note count.
  {
    const int level = (int)floor(g->chart.level);
    const float gauge_rate = level <= 7 ? 70.7f : level == 8 ? 70.0f : 75.0f;
    const float damage_rate = level <= 7 ? 0.625f : level == 8 ? 0.625f : 2.0f;
    const float volume[3] = {1.0f, 0.5f, -fabsf(damage_rate)};
    float finite = 0.4f;
    for (int route = 0; route < 3; ++route) {
      const float maxCombo = (float)route_notes[route] * (gauge_rate / 100.0f);
      const double rank = maxCombo > 0.0f ? 10000.0 / (double)maxCombo : (double)INFINITY;
      const double rank100 = rank / 100.0;
      const int infinite = isinf(rank100) != 0;
      if (!infinite) finite = (float)rank100;
      for (int j = 0; j < 3; ++j) {
        const float v = infinite ? finite * volume[j] * 3.0f : finite * volume[j];
        g->gauge_inc[route][j] = truncf(v * 10000.0f) / 10000.0f;
      }
    }
  }

  g->flash_l_don = g->flash_r_don = g->flash_l_ka = g->flash_r_ka = 0.0f;
  g->combo_pop = 0.0f;
  g->last_judge = 0;
  g->judge_timer = 0.0f;
  g->ring_timer = 0.0f;
  g->ring_kind = 0;
  g->active_roll_idx = -1;
  g->roll_counter = 0;
  g->roll_counter_timer = 0.0f;
  g->active_balloon_rem = 0;
  g->active_balloon_total = 0;
  g->balloon_timer = 0.0f;
  g->is_balloon_active = 0;
  g->last_hit_kind = 0;
  g->hit_timer = 0.0f;
  g->gogo_timer = -1.0f;  // no fireworks before the first #GOGOSTART
  g->prev_gogo = 0;
  g->full_gauge_sec = 0.0f;
  g->combo_announce_timer = 0.0f;
  g->combo_announce_val = 0;
  g->fly_next = 0;
  g->landed_timer = 0.0f;
  g->landed_kind = 0;
  g->gauge_prev_points = 0.0;
  g->gauge_cell_changed_ms = -1e12;
  g->balloon_pop_timer = 0.0f;
  g->kusudama_active = 0;
  g->kusudama_popped = 0;
  g->kusudama_rem = 0;
  g->kusudama_first_s = g->kusudama_last_s = g->kusudama_popped_s = 0.0;
  g->drum_squeeze_timer = 0.0f;
  g->stage_clear_alpha = 0.0f;
  g->expr_open_start = g->expr_fast_start = g->expr_angry_start = NAN;
  g->auto_flash_right = 0;
  memset(g->fly_notes, 0, sizeof g->fly_notes);

  emit(g, OTPV_ACT_START_SONG, s->ogg_path[0] ? s->ogg_path : NULL,
       g->chart.offset_ms, &g->songs[g->sel_song], g->sel_course, 0, 0, 0);
}

// SoulGaugeRules.ForChart: LEVEL 0 uses the Oni clear line on any course.
static int clear_cells(const OtpvGame* g) {
  int id=g->chart.course_id;
  return g->chart.level<=0 || id>=3 ? 40 : id==0 ? 30 : 35;
}

static void finish_song(OtpvGame* g) {
  emit(g, OTPV_ACT_STOP_SONG, NULL, 0, NULL, 0, 0, 0, 0);
  // Free the stage animations (header/scene/dancers) before the result screen loads its own.
  stage_shutdown();
  g->res_clear = g->gauge >= clear_cells(g)*200;
  if (g->res_clear && g->bad == 0 && g->mines == 0 && g->ok == 0 && g->good > 0) g->res_crown = 3;
  else if (g->res_clear && g->bad == 0 && g->mines == 0 && g->good + g->ok > 0) g->res_crown = 2;
  else if (g->res_clear) g->res_crown = 1;
  else g->res_crown = 0;

  g->res_rank = score_rank_from_kiwami(g->score, g->kiwami_threshold);
  // OurTaikoPlay: an AUTO play is not a player record; it must not touch the best score.
  // ResultSequence.HighScore: the plate drops in only for a recordable improvement
  // (ScoreDifference > 0), showing the difference, not the new best.
  int prev_best = 0;
  if (g->song_count > 0 && g->sel_course >= 0 &&
      g->sel_course < g->songs[g->sel_song].num_courses)
    prev_best = g->songs[g->sel_song].courses[g->sel_course].best_score;
  g->res_high_diff = (!g->auto_play && g->score > prev_best) ? g->score - prev_best : 0;
  if (!g->auto_play)
    emit(g, OTPV_ACT_SAVE_SCORE, NULL, 0, &g->songs[g->sel_song], g->sel_course,
         g->score, g->res_crown, g->res_rank);
  g->ending_active = 0;
  g->screen = OTPV_SCREEN_RESULT;
  g->end_timer = 0;
  g->res_page = 0;
  g->res_page_t = 1.0f;
  skin_evict("game/");
}

#define FLY_COUNT(g) ((int)(sizeof (g)->fly_notes / sizeof (g)->fly_notes[0]))

// NoteExpression.cs tier capture (PlaySession.Resolve): when the combo lands on a tier, the note's
// own beat rounded up starts that tier's open/close alternation. A miss and a rebuild restart it.
static void note_expression_capture(OtpvGame* g, const OtpvNote* n) {
  const double beat = ceil(n->beat - 1e-7);
  if (g->combo == 10) g->expr_open_start = beat;
  if (g->combo == 50) g->expr_fast_start = beat;
  if (g->combo == 100) g->expr_angry_start = beat;
}
#define ARC_SECONDS .5001f
static void launch_note(OtpvGame* g, int kind) {
  g->fly_notes[g->fly_next] = (OtpvFlyNote){.active=1, .kind=kind};
  g->fly_next = (g->fly_next+1) % FLY_COUNT(g);
}

// ScoreCounterView.Show: every increase starts a ScoreAdditionView row of its own (the rows
// overlap; a decrease clears them). Each row lives for ScoreAddition.anim's 0.4467 s.
static void score_add_push(OtpvGame* g, int points) {
  if (points <= 0) return;
  const int i = g->score_add_next;
  g->score_adds[i].start_ms = g->song_ms;
  g->score_adds[i].points = points;
  g->score_add_next = (i + 1) % 16;
}

static void apply_judge(OtpvGame* g, int kind, double offset_ms, int note_idx) {
  const int note_kind = g->chart.notes[note_idx].kind;
  const int mine = note_kind == OTPV_NOTE_MINE;  // PlaySession.Explode, shown as 不可
  g->chart.notes[note_idx].state = kind;
  // PlayerLane.OnJudged: a note nobody hit says nothing; 不可 is drawn for a press only.
  if (!g->chart.notes[note_idx].missed) {
    g->last_judge = kind;
    g->last_offset_ms = (float)offset_ms;
    g->judge_timer = 0.45f;
  }
  g->ring_kind = kind;
  g->ring_timer = 0.25f;

  int add_score = 0;
  const double* gauge_inc = g->gauge_inc[branch_gauge_route(&g->branch, &g->chart.notes[note_idx])];
  if (kind == 1 || kind == 2) {
    if (!g->auto_play) {
      if (g->hit_offset_count < 4096) g->hit_offsets[g->hit_offset_count++] = (float)offset_ms;
      if (offset_ms < -0.5) g->res_early++;
      else if (offset_ms > 0.5) g->res_late++;
      else g->res_exact++;
    }
  }
  const double prev_points = g->gauge;
  if (kind == 1) {
    if (note_kind == OTPV_NOTE_ADLIB) g->adlib_good++; else g->good++;
    g->combo++;
    add_score = g->base_good_score;
    g->gauge = gauge_apply(g->gauge, gauge_inc[0]);
    g->offset_sum += offset_ms;
    g->offset_count++;
    note_expression_capture(g, &g->chart.notes[note_idx]);
  } else if (kind == 2) {
    if (note_kind == OTPV_NOTE_ADLIB) g->adlib_ok++; else g->ok++;
    g->combo++;
    add_score = g->base_ok_score;
    g->gauge = gauge_apply(g->gauge, gauge_inc[1]);
    g->offset_sum += offset_ms;
    g->offset_count++;
    note_expression_capture(g, &g->chart.notes[note_idx]);
  } else {
    if (mine) g->mines++; else g->bad++;
    g->combo = 0;
    g->gauge = gauge_apply(g->gauge, mine ? -4.0 : gauge_inc[2]);  // SoulGauge.MineDamage
  }
  if (!mine) branch_count_judge(&g->branch, &g->chart.notes[note_idx], kind, add_score);
  // SoulGaugeView.SetPoints: previousPoints is the value before this judgment and a rise marks
  // cellChangedAt = time; any other change (a miss, or a judgment that raises nothing) puts it
  // out of reach, so a cell that was fading in becomes solid.
  g->gauge_prev_points = prev_points;
  if (g->gauge > prev_points) g->gauge_cell_changed_ms = g->song_ms;
  else g->gauge_cell_changed_ms = -1e12;
  if (g->gauge < 10000.0) g->full_gauge_sec = 0;
  if (g->combo > g->max_combo) g->max_combo = g->combo;
  if (add_score > 0) {
    g->score += add_score;
    score_add_push(g, add_score);
    g->score_pop = add_score;
    g->score_pop_timer = 0.45f;
    g->combo_pop = 1.0f;
  }
  // NoteArcView.Spawn: a big note hit leaves a trail of firework sparks along its arc.
  if ((kind == 1 || kind == 2) &&
      note_is_big(note_kind)) {
    g->trail_start_ms[g->trail_next] = g->song_ms;
    g->trail_next = (g->trail_next + 1) % 16;
  }
  // PlayScoreRankView.ShowScore: restart the HUD badge's drift clip only when the live score
  // enters another rank.
  {
    const int nr = score_rank_from_kiwami(g->score, g->kiwami_threshold);
    if (nr != g->play_rank) {
      g->play_rank = nr;
      g->play_rank_changed_ms = g->song_ms;
    }
  }
  // PlayerLane.MissStreak + DonLaneDriver.OnJudged: Bad streaks drive Miss/Miss6, every tenth
  // non-long note outside GOGO plays the Combo cheer, and any Good/Ok ends the streak.
  if (kind == 3) {
    g->miss_streak++;
    if (!g->gogo_active && g->miss_streak <= 6)
      don3d_react(g->miss_streak == 6 ? DON_ANIM_MISS6 : DON_ANIM_MISS);
  } else if (kind == 1 || kind == 2) {
    g->miss_streak = 0;
    if (!g->gogo_active && g->combo > 0 && g->combo % 10 == 0) don3d_react(DON_ANIM_COMBO);
  }
  if (kind == 1 || kind == 2) {
    g->last_hit_kind = note_kind;
    // SpawnArc: an Ad-Lib flies as the small note of the struck drum, autoplay's as a don.
    launch_note(g, note_kind != OTPV_NOTE_ADLIB ? note_kind : g->struck_ka && !g->auto_play ? OTPV_NOTE_KA : OTPV_NOTE_DON);
    if (note_kind == OTPV_NOTE_ADLIB) emit(g, OTPV_ACT_SFX_ADLIB, NULL, 0, NULL, 0, 0, 0, 0);
    g->hit_timer = 0.35f;
  }
  if (g->combo == 50 || (g->combo >= 100 && g->combo % 100 == 0)) {
    g->combo_announce_timer = 1.7667f;
    g->combo_announce_val = g->combo;
    // Original combo voice files (Sounds/combo/{50,100,...}_1p.ogg).
    if (g->combo == 50) emit(g, OTPV_ACT_SFX_COMBO_50, NULL, 0, NULL, 0, 0, 0, 0);
    else if (g->combo >= 1000) emit(g, OTPV_ACT_SFX_COMBO_1000, NULL, 0, NULL, 0, 0, 0, 0);
    else {
      switch (g->combo) {
        case 100: emit(g, OTPV_ACT_SFX_COMBO_100, NULL, 0, NULL, 0, 0, 0, 0); break;
        case 200: emit(g, OTPV_ACT_SFX_COMBO_200, NULL, 0, NULL, 0, 0, 0, 0); break;
        case 300: emit(g, OTPV_ACT_SFX_COMBO_300, NULL, 0, NULL, 0, 0, 0, 0); break;
        case 400: emit(g, OTPV_ACT_SFX_COMBO_400, NULL, 0, NULL, 0, 0, 0, 0); break;
        case 500: emit(g, OTPV_ACT_SFX_COMBO_500, NULL, 0, NULL, 0, 0, 0, 0); break;
        case 600: emit(g, OTPV_ACT_SFX_COMBO_600, NULL, 0, NULL, 0, 0, 0, 0); break;
        case 700: emit(g, OTPV_ACT_SFX_COMBO_700, NULL, 0, NULL, 0, 0, 0, 0); break;
        case 800: emit(g, OTPV_ACT_SFX_COMBO_800, NULL, 0, NULL, 0, 0, 0, 0); break;
        case 900: emit(g, OTPV_ACT_SFX_COMBO_900, NULL, 0, NULL, 0, 0, 0, 0); break;
        default: break;
      }
    }
  }
}

// PlaySession.Pending: not resolved yet, and on a route that is played.
static int note_pending(const OtpvGame* g, const OtpvNote* n) {
  return n->state == 0 && branch_active(&g->chart, n->branch, n->route);
}
static int note_is_ka(const OtpvNote* n) { return n->kind == OTPV_NOTE_KA || n->kind == OTPV_NOTE_BIG_KA; }
// The notes OpenTaiko judges from the nearest, whatever the colour.
static int note_is_loose(const OtpvNote* n) { return n->kind == OTPV_NOTE_ADLIB || n->kind == OTPV_NOTE_MINE; }

// PlaySession.HitLong and the views it feeds: one hit on a drumroll, balloon or kusudama.
static void hit_long(OtpvGame* g, OtpvNote* n, int is_ka) {
  n->roll_hits++;
  g->rolls++;
  g->score += 100;
  score_add_push(g, 100);
  g->score_pop = 100;
  g->score_pop_timer = 0.45f;
  branch_count_long(&g->branch, n, 100);
  if (n->kind == OTPV_NOTE_ROLL || n->kind == OTPV_NOTE_BIG_ROLL) {
    g->roll_counter = n->roll_hits;
    stage_renda_hit();
    // DrumrollCounterView: the clip (DrumrollCounter.anim) runs 2.698 s from the last hit;
    // the counter goes away when it has run out, and its last 166 ms fade the bubble.
    g->roll_counter_timer = 2.698f;
    g->is_balloon_active = 0;
    g->ring_kind = 1;
    g->ring_timer = 0.14f;
    launch_note(g, (n->kind == OTPV_NOTE_BIG_ROLL ? 3 : 1) + !!is_ka);
    return;
  }
  const double now_s = g->song_ms * 0.001;
  if (n->kind == OTPV_NOTE_KUSUDAMA) {
    if (!g->kusudama_active) {
      g->kusudama_active = 1;
      g->kusudama_popped = 0;
      g->kusudama_first_s = now_s;
    }
    g->kusudama_last_s = now_s;
    g->kusudama_rem = n->balloon_hits - n->roll_hits;
    if (g->kusudama_rem < 0) g->kusudama_rem = 0;
  } else {
    // BalloonCounterView.RecordHit: total, remaining and the stretch clip restart; the
    // drumroll counter is a different view (PlayerLane sends rolls there only).
    g->is_balloon_active = 1;
    g->active_balloon_total = n->balloon_hits;
    g->active_balloon_rem = n->balloon_hits - n->roll_hits;
    if (g->active_balloon_rem < 0) g->active_balloon_rem = 0;
    g->balloon_timer = 0.65f;
  }
  g->ring_kind = 1;
  g->ring_timer = 0.16f;
  // BalloonCounterView.IsPopped = total > 0 && hits >= total: a BALLOON 0 never pops.
  const int popped = n->balloon_hits > 0 && n->roll_hits >= n->balloon_hits;
  if (popped) {
    if (n->kind == OTPV_NOTE_BALLOON) {
      launch_note(g, OTPV_NOTE_BIG_DON);
      g->is_balloon_active = 0;
      g->balloon_pop_timer = 0.166f;
    } else {
      g->kusudama_popped = 1;
      g->kusudama_popped_s = now_s;
    }
    n->state = 4;
    if (!g->opt_mute) emit(g, n->kind == OTPV_NOTE_BALLOON ? OTPV_ACT_SFX_BALLOON : OTPV_ACT_SFX_KUSUDAMA, NULL, 0, NULL, 0, 0, 0, 0);
  }
  // DonLaneDriver: BalloonHit on every balloon hit (first hit brings the loop, the popping
  // hit ends with BalloonSuccess); KusudamaHit starts the pump, breaks into the failure.
  if (n->kind == OTPV_NOTE_BALLOON) don3d_balloon_hit(g->song_ms, n->roll_hits, n->balloon_hits, popped);
  else don3d_kusu_hit(g->song_ms, g->kusudama_popped ? 1 : 0);
}

static void drum_feedback(OtpvGame* g, int is_ka, int is_right) {
  // DrumFlash.anim: the overlay is enabled for 0.12 s from its own hit, then off. The lane drum
  // itself never scales (it is the bottom touch DrumPad that squeezes, and that is not drawn here).
  if (is_ka) {
    if (is_right) g->flash_r_ka = 0.12f; else g->flash_l_ka = 0.12f;
    if (!g->opt_mute) emit(g, OTPV_ACT_SFX_KA, NULL, 0, NULL, 0, 0, 0, 0);
  } else {
    if (is_right) g->flash_r_don = 0.12f; else g->flash_l_don = 0.12f;
    if (!g->opt_mute) emit(g, OTPV_ACT_SFX_DON, NULL, 0, NULL, 0, 0, 0, 0);
  }
}

// PlaySession.NextInLane: the earliest pending don or ka note from `start` on; a Kadon is in both lanes.
static int next_in_lane(const OtpvGame* g, int ka, int start) {
  for (int i = start; i < g->chart.note_count; ++i) {
    const OtpvNote* n = &g->chart.notes[i];
    if (note_is_long(n) || note_is_loose(n) || !note_pending(g, n)) continue;
    if (note_is_ka(n) == ka || n->kind == OTPV_NOTE_KADON) return i;
  }
  return -1;
}

// PlaySession.KadonWaits: the first colour of Kadon `i` came less than KadonWait (50 ms) ago.
static int kadon_waits(const OtpvGame* g, int i) {
  return i >= 0 && g->kadon_waiting == i && note_pending(g, &g->chart.notes[i]) &&
         g->song_ms - g->kadon_first_ms < 50.0;
}

// PlaySession.NearestTarget: an Ad-Lib or mine takes a press of either colour within 可. The latest
// past one hides the older notes; a past note after it within 可 comes first; past and future then go
// to the nearer when the past one is an Ad-Lib or mine, else to the past note unless only it is 不可.
// -1 when the press goes to `target`.
static int nearest_target(const OtpvGame* g, int target, double ok_ms, double bad_ms) {
  const double now = g->song_ms;
  int past = -1, future = -1;
  for (int i = 0; i < g->chart.note_count && g->chart.notes[i].time_ms <= now + ok_ms; ++i) {
    const OtpvNote* n = &g->chart.notes[i];
    if (!note_is_loose(n) || !note_pending(g, n) || now - n->time_ms > ok_ms) continue;
    if (n->time_ms <= now) past = i;
    else if (future < 0) future = i;
  }
  if (past < 0 && future < 0) return -1;
  const double offset = target >= 0 ? g->chart.notes[target].time_ms - now : 1e30;
  const int note = fabs(offset) <= bad_ms;
  if (note && offset <= 0.0 && fabs(offset) <= ok_ms &&
      (past < 0 || g->chart.notes[target].time_ms > g->chart.notes[past].time_ms))
    return -1;
  const int note_first = note && offset > 0.0 &&
                         (future < 0 || g->chart.notes[target].time_ms < g->chart.notes[future].time_ms);
  if (past < 0) return note_first ? -1 : future;
  if (!note_first && future < 0) return past;
  const double ahead = note_first ? offset : g->chart.notes[future].time_ms - now;
  return ahead < now - g->chart.notes[past].time_ms ? (note_first ? -1 : future) : past;
}

// PlaySession.Hit: don and ka are separate lanes, so a press judges the front of its own colour's
// lane whatever waits in the other; a press no note takes counts for a long note under it.
static void handle_drum_hit(OtpvGame* g, int is_ka, int is_right) {
  if (!g->has_chart) return;
  g->struck_ka = is_ka;
  drum_feedback(g, is_ka, is_right);
  double good_ms, ok_ms, bad_ms;
  play_windows(g, &good_ms, &ok_ms, &bad_ms);
  const double now = g->song_ms;
  int target = next_in_lane(g, is_ka, 0);
  if (target >= 0 && now > g->chart.notes[target].time_ms + ok_ms) {
    // A front note already past 可 yields to the next one of its lane once that one is within 可,
    // unless any other pending note lies between them.
    const int next = next_in_lane(g, is_ka, target + 1);
    if (next >= 0 && now > g->chart.notes[next].time_ms - ok_ms) {
      int between = 0;
      for (int i = target + 1; i < next; ++i) between |= note_pending(g, &g->chart.notes[i]);
      if (!between) target = next;
    }
  }
  // The other colour within the wait completes a Kadon, judged at its first hit.
  const int completes = kadon_waits(g, target) && g->kadon_first_ka != is_ka;
  const int nearest = completes ? -1 : nearest_target(g, target, ok_ms, bad_ms);
  if (nearest >= 0) {
    const double d = now - g->chart.notes[nearest].time_ms;
    const int mine = g->chart.notes[nearest].kind == OTPV_NOTE_MINE;
    apply_judge(g, mine ? 3 : fabs(d) <= good_ms ? 1 : 2, mine ? 0.0 : d, nearest);
    return;
  }
  if (target >= 0) {
    const double d = (completes ? g->kadon_first_ms : now) - g->chart.notes[target].time_ms;
    if (fabs(d) <= bad_ms) {
      const int result = fabs(d) <= good_ms ? 1 : fabs(d) <= ok_ms ? 2 : 3;
      if (g->chart.notes[target].kind == OTPV_NOTE_KADON && !completes &&
          (result != 3 || kadon_waits(g, target))) {
        // A 良 or 可 first hit waits; the same colour again is an empty hit. A wait that ran out
        // starts over, and the note is missed once its window passes.
        if (!kadon_waits(g, target)) {
          g->kadon_waiting = target;
          g->kadon_first_ms = now;
          g->kadon_first_ka = is_ka;
        }
        return;
      }
      if (g->kadon_waiting == target) g->kadon_waiting = -1;
      apply_judge(g, result, d, target);
      return;
    }
  }
  for (int i = 0; i < g->chart.note_count && g->chart.notes[i].time_ms <= now; ++i) {
    OtpvNote* n = &g->chart.notes[i];
    if (!note_is_long(n) || now > n->end_ms || !note_pending(g, n)) continue;
    if (is_ka && (n->kind == OTPV_NOTE_BALLOON || n->kind == OTPV_NOTE_KUSUDAMA)) continue;
    hit_long(g, n, is_ka);
    return;
  }
}

// Whether another long note of this kind is still being rolled.
static int long_running(const OtpvGame* g, int kind) {
  for (int j = 0; j < g->chart.note_count; ++j) {
    const OtpvNote* m = &g->chart.notes[j];
    if (m->kind == kind && note_pending(g, m) && g->song_ms >= m->time_ms && g->song_ms <= m->end_ms) return 1;
  }
  return 0;
}

// PlaySession.AdvanceNotes: autoplay strikes the notes reached by `ms`, a window that passed
// makes a miss, and a long note is resolved the moment its end passes.
static void advance_notes(OtpvGame* g, double ms) {
  double good_ms, ok_ms, bad_ms;
  play_windows(g, &good_ms, &ok_ms, &bad_ms);
  for (int i = 0; i < g->chart.note_count && g->chart.notes[i].time_ms <= ms; ++i) {
    OtpvNote* n = &g->chart.notes[i];
    if (!note_pending(g, n)) continue;
    if (!note_is_long(n)) {
      if (g->auto_play && n->kind != OTPV_NOTE_MINE) {
        // PlayerLane.OnJudged (AutoPlay): Feedback alternates the actual striking hands
        // (nextAutoRight), not the note index parity.
        const int ka = note_is_ka(n);
        if (ka) {
          if (g->auto_flash_right) g->flash_r_ka = 0.12f; else g->flash_l_ka = 0.12f;
          emit(g, OTPV_ACT_SFX_KA, NULL, 0, NULL, 0, 0, 0, 0);
        } else {
          if (g->auto_flash_right) g->flash_r_don = 0.12f; else g->flash_l_don = 0.12f;
          emit(g, OTPV_ACT_SFX_DON, NULL, 0, NULL, 0, 0, 0, 0);
        }
        if (n->kind == OTPV_NOTE_KADON) {  // don and ka together, with opposite hands
          if (g->auto_flash_right) g->flash_l_ka = 0.12f; else g->flash_r_ka = 0.12f;
          emit(g, OTPV_ACT_SFX_KA, NULL, 0, NULL, 0, 0, 0, 0);
        }
        g->auto_flash_right = !g->auto_flash_right;
        apply_judge(g, 1, 0.0, i);
      } else if (note_is_loose(n)) {
        // Nobody hit it: it just goes, never 不可 and never a miss. A mine scrolls on.
        if (ms - n->time_ms > ok_ms) {
          n->state = 4;
          n->missed = n->kind == OTPV_NOTE_MINE;
        }
      } else if (ms - n->time_ms > bad_ms) {
        n->missed = 1;
        apply_judge(g, 3, bad_ms, i);
      }
      continue;
    }
    if (ms <= n->end_ms) continue;
    n->state = 4;
    // BalloonCounterView.ShowTime: an unpopped balloon's counter goes away at once at
    // `time > endTime` (only a popped one fades for PopFadeSeconds 166 ms).
    if (n->kind == OTPV_NOTE_BALLOON && g->is_balloon_active && !long_running(g, OTPV_NOTE_BALLOON)) {
      g->is_balloon_active = 0;
      g->active_balloon_rem = 0;
    }
    // KusudamaView.ShowTime: an unbroken ball goes away once no member is rolling any more
    // (Kusudama.IsRolling requires time >= Time && !Resolved; EndTime resolves it).
    if (n->kind == OTPV_NOTE_KUSUDAMA && g->kusudama_active && !g->kusudama_popped &&
        !long_running(g, OTPV_NOTE_KUSUDAMA)) {
      g->kusudama_active = 0;
      g->kusudama_rem = 0;
    }
  }
}

// PlaySession.Advance: a long frame is split at each #LEVELHOLD, branch decision and #SECTION;
// the notes due by then are judged first.
static void play_advance(OtpvGame* g) {
  while (g->branch.next_event < g->chart.event_count &&
         g->chart.events[g->branch.next_event].time_ms <= g->song_ms) {
    advance_notes(g, g->chart.events[g->branch.next_event].time_ms);
    branch_apply_event(&g->branch, &g->chart);
  }
  advance_notes(g, g->song_ms);
}

// BranchLaneView.Select / ShowTime: BranchChange.anim runs 1.392 s from a change of the route shown.
#define BRANCH_CHANGE_MS 1392.0
static void drive_branch_lane(OtpvGame* g) {
  const int next = branch_display_at(&g->chart, g->song_ms);
  if (next != g->lane_route) {
    g->lane_prev_route = g->lane_route;
    g->lane_route = next;
    g->lane_changed_ms = g->song_ms;
    g->lane_animating = 1;
  }
  if (g->song_ms - g->lane_changed_ms >= BRANCH_CHANGE_MS) g->lane_animating = 0;
}

void game_init(OtpvGame* g, const char* songs_dir, const char* scores_path, OtpvCallbacks cb) {
  memset(g, 0, sizeof *g);
  g->cb = cb;
  g->screen = OTPV_SCREEN_ENTRY;
  g->song_count = songlib_scan(songs_dir, g->songs, OTPV_MAX_SONGS);
  songlib_load_scores(scores_path, g->songs, g->song_count);
  g->opt_speed = 10;  // PlayOptions.DefaultSpeed
  g->diff_focus = 3;
  g->bg_genre = 0;
  g->prev_bg_genre = 0;
  g->bg_fade_t = 1.0f;
  g->genre_filter = -1;
  g->select_view = 0;
  g->folder_sel = 0;
  // SongSelectScene.Boards.cs BindFolder: the wheel's rows are the library's own genre folders
  // (Manager.Folders), in scan order, plus the random pick and the back row.
  for (int i = 0; i < g->song_count && g->genre_count < 12; ++i) {
    const char* gn = g->songs[i].genre;
    int k = 0;
    for (; k < g->genre_count; ++k) if (!strcmp(g->genre_names[k], gn)) break;
    if (k == g->genre_count) {
      snprintf(g->genre_names[k], sizeof g->genre_names[k], "%s", gn);
      g->genre_skin[k] = g->songs[i].genre_color_idx;
      g->genre_count = k + 1;
    }
    g->genre_counts[k]++;
  }
  g->sel_song = 0;
  // Prefer Oni when available so the Song Select preview looks iconic
  if (g->song_count > 0) {
    g->sel_course = (g->songs[0].num_courses >= 4) ? 3 : (g->songs[0].num_courses - 1);
  }
}

void game_fini(OtpvGame* g) {
  if (g->has_chart) {
    songlib_free_chart(&g->chart);
    g->has_chart = 0;
  }
}

static int course_slot(const OtpvGame* g) {
  int id = g->songs[g->sel_song].courses[g->sel_course].course_id;
  return id > 3 ? 3 : id;
}

static int course_slot_of_id(int id) { return id > 3 ? 3 : id; }

// DifficultyCursor.VisibleCourses: Oni and Edit/Ura share the fourth column.
static int course_has_id(const OtpvSongEntry* s, int id) {
  for (int i = 0; i < s->num_courses; ++i)
    if (s->courses[i].course_id == id) return 1;
  return 0;
}

static int course_index_for_slot(const OtpvSongEntry* s, int slot, int current) {
  if (current >= 0 && current < s->num_courses &&
      course_slot_of_id(s->courses[current].course_id) == slot)
    return current;  // keep Ura chosen when moving back onto the shared column
  int fallback = -1;
  for (int i = 0; i < s->num_courses; ++i) {
    int id = s->courses[i].course_id;
    if (course_slot_of_id(id) != slot) continue;
    if (id == slot) return i;
    if (fallback < 0) fallback = i;
  }
  return fallback;
}

static void toggle_ura_course(OtpvGame* g) {
  const OtpvSongEntry* s = &g->songs[g->sel_song];
  int oni = -1, ura = -1;
  for (int i = 0; i < s->num_courses; ++i) {
    if (s->courses[i].course_id == 3) oni = i;
    else if (s->courses[i].course_id == 4) ura = i;
  }
  if (oni < 0 || ura < 0) return;
  int id = s->courses[g->sel_course].course_id;
  g->sel_course = (id == 4) ? oni : ura;
}

// PlayOptions.StepSpeed: 0.1 steps to 2.0, then 3.0 and 4.0, wrapping at both ends.
static int option_step_speed(int value, int direction) {
  if (direction > 0) {
    if (value >= 40) return 1;
    if (value >= 30) return 40;
    if (value >= 20) return 30;
    return value + 1;
  }
  if (value <= 1) return 40;
  if (value <= 20) return value - 1;
  if (value <= 30) return 20;
  return 30;
}

static void change_option_value(OtpvGame* g, int direction) {
  switch (g->option_row) {
    case 0: g->auto_play = !g->auto_play; break;
    case 1: g->opt_speed = option_step_speed(g->opt_speed, direction); break;
    case 2: g->opt_display = !g->opt_display; break;
    case 3: g->opt_inverse = !g->opt_inverse; break;
    case 4: g->opt_random = (g->opt_random + direction + 3) % 3; break;
    case 5: break;  // 演奏スキップ is greyed in single play (OptionMenu.IsGreyed)
    case 6: g->opt_mute = !g->opt_mute; break;
  }
  g->opt_nudge_dir = direction;
  g->opt_nudge_timer = 0.25f;
  emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
}

static int folder_skin_idx(int genre_idx) {
  static const int map[8] = {1, 2, 3, 6, 7, 10, 5, 4};
  return (genre_idx >= 0 && genre_idx < 8) ? map[genre_idx] : 0;
}

static int genre_bg_idx(int genre_idx) {
  static const int map[8] = {1, 2, 3, 6, 7, 1, 5, 4};
  return (genre_idx >= 0 && genre_idx < 8) ? map[genre_idx] : 0;
}

static int genre_song_count(const OtpvGame* g, int folder) {
  if (folder < 0 || folder >= g->genre_count) return 0;
  int n = 0;
  for (int i = 0; i < g->song_count; ++i)
    if (!strcmp(g->songs[i].genre, g->genre_names[folder])) ++n;
  return n;
}

// SongSelectScene.cs: backgroundTiles and folderBoards are indexed by the genre id itself
// (genreBackgrounds[currentGenre], folderBoards[board.Genre]) -- not by a palette remap.
static int folder_bg_idx(const OtpvGame* g, int folder) {
  (void)g;
  return folder < 0 ? 0 : (folder % 10);
}

static int folder_skin_of(const OtpvGame* g, int folder) {
  (void)g;
  return folder < 0 ? 0 : (folder % 12);
}

// The genre folder a song belongs to (scan order = the manager's genre id).
static int song_folder_of(const OtpvGame* g, int song) {
  if (song < 0 || song >= g->song_count) return -1;
  for (int k = 0; k < g->genre_count; ++k)
    if (!strcmp(g->songs[song].genre, g->genre_names[k])) return k;
  return -1;
}

static void set_bg_genre(OtpvGame* g, int next_bg) {
  if (next_bg < 0 || next_bg > 9) next_bg = 0;
  if (next_bg == g->bg_genre) return;
  g->prev_bg_genre = g->bg_genre;
  g->bg_genre = next_bg;
  g->bg_fade_t = 0.0f;
}

static float settle(float x, float dt) {
  float next = x * expf(-20 * dt);
  return fabsf(next) < .015f ? 0 : next;
}

// 3D Don (DonLaneDriver.Update): BPM/beat drive the motion, the gauge/gogo/clear/miss states
// pick it. The beat is PlaySession.BeatAt.
static void drive_play_don(OtpvGame* g) {
  if (!g->has_chart) return;
  const double don_beat = branch_beat_at(&g->chart, g->song_ms);
  const double clear_points = (double)clear_cells(g) * 200.0;
  don3d_drive(g->song_ms, g->cur_bpm, don_beat, g->gogo_active, g->gauge >= 10000.0,
              g->gauge >= clear_points, g->miss_streak,
              (g->is_balloon_active || g->balloon_pop_timer > 0.0f) ? 1 : 0,
              (g->kusudama_active && !g->kusudama_popped) ? 1 : 0);
}

// ResultSequence.cs: when the values start landing (after the fade, the gauge and a wait), and row r.
static float result_score_start(const OtpvGame* g) {
  int cells = (int)floorf((float)(g->gauge / 200.0));
  cells = cells < 0 ? 0 : cells > 50 ? 50 : cells;
  return 0.4166667f + 0.8333333f + (float)cells * 0.0583333f + 0.8333333f;
}
static float result_row_land(const OtpvGame* g, int r) {
  return result_score_start(g) + (float)r * 0.4166667f;
}

// EntryDons.Drop: how far below its rest a joining Don is, ms after the join.
static float entry_don_drop(double ms) {
  const double rise_ms = 317.0, settle_ms = 500.0;
  const float rise = 615.0f, rest = 510.0f;
  if (ms <= 0.0) return rest;
  if (ms < rise_ms) {
    const double u = ms / rise_ms;
    return (float)(rest - rise * u * u);
  }
  if (ms < settle_ms) {
    const double u = (ms - rise_ms) / (settle_ms - rise_ms);
    return (float)(rest - rise + (rise - rest) * (1.0 - (1.0 - u) * (1.0 - u)));
  }
  return 0.0f;
}

// The menus' Don: placed when its screen comes on (DonStage.Place), then run on the clock.
static void drive_menu_don(OtpvGame* g, float dt_sec) {
  const int scene = g->screen == OTPV_SCREEN_ENTRY ? (g->entry_joined ? OTPV_DON_ENTRY : OTPV_DON_NONE)
                  : g->screen == OTPV_SCREEN_SELECT ? OTPV_DON_SELECT
                  : g->screen == OTPV_SCREEN_PLAY   ? OTPV_DON_PLAY  // start_song resets it
                  : g->screen == OTPV_SCREEN_RESULT ? OTPV_DON_RESULT
                                                    : OTPV_DON_NONE;
  if (scene != g->don_scene) {
    g->don_scene = scene;
    g->don_ms = 0.0;
    g->don_option_open = g->don_result_miss = 0;
    if (scene == OTPV_DON_ENTRY) {
      don3d_place(215.0f, 910.0f, 1.0f, DON_ANIM_ENTRY_IN);  // EntryDons.Seat1P
    } else if (scene == OTPV_DON_SELECT) {
      don3d_place(225.0f, 925.0f, 1.0f, DON_ANIM_SELECT_LOOP);  // DonStage.SongSelect1P
    } else if (scene == OTPV_DON_RESULT) {
      don3d_place(238.0f, 919.0f, 0.865f, DON_ANIM_NORMAL);  // DonStage.Result, ResultScale
      if (!g->res_clear) don3d_set_anim(DON_ANIM_MISS_NORMAL);
    }
  } else {
    g->don_ms += dt_sec * 1000.0;
  }
  if (scene == OTPV_DON_NONE || scene == OTPV_DON_PLAY) return;
  if (scene == OTPV_DON_ENTRY) {
    don3d_move(215.0f, 910.0f + entry_don_drop(g->don_ms));
  } else if (scene == OTPV_DON_SELECT) {
    const int open = g->select_phase == 2 && g->option_open;
    if (open != g->don_option_open) {
      g->don_option_open = open;
      don3d_set_anim(open ? DON_ANIM_SELECT_PANEL_UP : DON_ANIM_SELECT_PANEL_DOWN);
    }
  } else if (!g->res_clear && !g->don_result_miss && g->end_timer >= result_row_land(g, 4)) {
    // ResultBoard.DrawDon: a failed gauge sulks once the five rows have landed
    g->don_result_miss = 1;
    don3d_set_anim(DON_ANIM_MISS6);
  }
  don3d_update(g->don_ms);
}

static void update_screen(OtpvGame* g, float dt_sec, double external_song_ms, int use_external_clock,
                          uint32_t pressed) {
  if (dt_sec > 0.05f) dt_sec = 0.05f;
  g->time_sec += dt_sec;

  if (g->screen == OTPV_SCREEN_PLAY && g->intro_curtain) {
    g->intro_curtain_t += dt_sec;
    if (g->intro_curtain_t >= 0.532f) {
      g->intro_curtain = 0;
      skin_evict("global/rainbow_transition/");
    }
  }

  // Decay drum flashes (DrumFlash.anim runs 0.12 s, then the overlay switches off)
  if (g->flash_l_don > 0.0f) g->flash_l_don = fmaxf(0.0f, g->flash_l_don - dt_sec);
  if (g->flash_r_don > 0.0f) g->flash_r_don = fmaxf(0.0f, g->flash_r_don - dt_sec);
  if (g->flash_l_ka > 0.0f)  g->flash_l_ka = fmaxf(0.0f, g->flash_l_ka - dt_sec);
  if (g->flash_r_ka > 0.0f)  g->flash_r_ka = fmaxf(0.0f, g->flash_r_ka - dt_sec);
  if (g->screen==OTPV_SCREEN_PLAY && !g->paused && g->gauge>=10000) g->full_gauge_sec += dt_sec;
  if (g->combo_pop > 0.0f)   g->combo_pop -= dt_sec * 7.0f;
  if (g->score_pop_timer > 0.0f) g->score_pop_timer -= dt_sec;
  if (g->judge_timer > 0.0f) g->judge_timer -= dt_sec;
  if (g->ring_timer > 0.0f)  g->ring_timer -= dt_sec;
  if (g->roll_counter_timer > 0.0f) g->roll_counter_timer -= dt_sec;
  if (g->hit_timer > 0.0f) g->hit_timer -= dt_sec;
  if (g->combo_announce_timer > 0.0f) g->combo_announce_timer -= dt_sec;
  if (g->balloon_pop_timer > 0.0f) g->balloon_pop_timer -= dt_sec;
  if (g->balloon_timer > 0.0f) g->balloon_timer -= dt_sec;
  if (g->drum_squeeze_timer > 0.0f) g->drum_squeeze_timer = fmaxf(0.0f, g->drum_squeeze_timer - dt_sec);
  if (g->opt_nudge_timer > 0.0f) g->opt_nudge_timer = fmaxf(0.0f, g->opt_nudge_timer - dt_sec);
  if (g->score_table_fade < 1.0f) g->score_table_fade = fminf(1.0f, g->score_table_fade + dt_sec / 0.15f);
  if (g->bg_fade_t < 1.0f) g->bg_fade_t = fminf(1.0f, g->bg_fade_t + dt_sec / 0.2f);
  if (g->screen == OTPV_SCREEN_SELECT && g->song_count > 0) {
    const OtpvSongEntry* cs = &g->songs[g->sel_song];
    if (cs->num_courses > 0 && g->sel_course >= 0 && g->sel_course < cs->num_courses) {
      int cid = cs->courses[g->sel_course].course_id;
      int board_id = cid >= 3 ? 5 : cid;
      if (board_id != g->score_table_last_id) {
        g->score_table_last_id = board_id;
        g->score_table_fade = 0.0f;
      }
    }
  }

  // ---------------------------------------------------------------- Entry
  if (g->screen == OTPV_SCREEN_ENTRY) {
    if (!g->entry_joined) {
      if (pressed & (OTPV_BTN_CIRCLE | OTPV_BTN_START | OTPV_BTN_CROSS)) {
        g->entry_joined = 1;
        g->time_sec = 0;
        emit(g, OTPV_ACT_SFX_OK, NULL, 0, NULL, 0, 0, 0, 0);
      }
      return;
    }
    if (pressed & OTPV_BTN_CROSS) {
      g->entry_joined = 0;
      g->time_sec = 0;
      return;
    }
    if (pressed & (OTPV_BTN_LEFT | OTPV_BTN_RIGHT | OTPV_BTN_UP | OTPV_BTN_DOWN)) {
      g->entry_auto_mode = !g->entry_auto_mode;
      emit(g, OTPV_ACT_SFX_ENTRY_SELECT, NULL, 0, NULL, 0, 0, 0, 0);
    }
    if (pressed & (OTPV_BTN_CIRCLE | OTPV_BTN_START)) {
      g->auto_play = g->entry_auto_mode;
      skin_evict("entry/");
      emit(g, OTPV_ACT_SFX_OK, NULL, 0, NULL, 0, 0, 0, 0);
      g->screen = OTPV_SCREEN_SELECT;
      g->select_phase = 1;
      g->wheel_offset = 0;
      clamp_course(g);
    }
    return;
  }

  
  // ---------------------------------------------------------------- Song Select
  if (g->screen == OTPV_SCREEN_SELECT) {
    g->wheel_offset = settle(g->wheel_offset, dt_sec);
    g->cursor_offset = settle(g->cursor_offset, dt_sec);
    // SongSelectScene.cs ChangeGenre(Manager.FocusedItem.Genre): the backdrop follows the
    // focused item's genre -- the folder row in the folder view, the focused song's genre
    // otherwise -- with the 200 ms crossfade (GenreFadeMs).
    {
      const int want = g->select_view == 1 ? g->folder_sel : song_folder_of(g, g->sel_song);
      set_bg_genre(g, want >= 0 ? (want % 10) : 0);
    }
    if (g->select_phase == 1) {
      if (pressed & (OTPV_BTN_TRI | OTPV_BTN_L | OTPV_BTN_R)) {
        g->select_view = !g->select_view;
        g->wheel_offset = 0.0f;
        g->folder_sel_at = g->time_sec;
        if (g->select_view == 1) {
          set_bg_genre(g, g->folder_sel < g->genre_count ? folder_bg_idx(g, g->folder_sel) : 0);
        } else {
          set_bg_genre(g, g->genre_filter >= 0 ? folder_bg_idx(g, g->genre_filter) : 0);
        }
        emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
        return;
      }
      if (g->select_view == 1) {
        // Folder wheel: the library's genre folders, then the random pick, then back.
        const int total = g->genre_count + 2;
        const int random_row = total - 2, back_row = total - 1;
        int step = !!(pressed & (OTPV_BTN_DOWN | OTPV_BTN_RIGHT)) -
                   !!(pressed & (OTPV_BTN_UP | OTPV_BTN_LEFT));
        if (step) {
          g->wheel_offset = fmaxf(-2, fminf(2, g->wheel_offset + step));
          g->folder_sel = (g->folder_sel + step + total) % total;
          g->folder_sel_at = g->time_sec;  // replay the folder_board open clip on the new row
          set_bg_genre(g, g->folder_sel < g->genre_count ? folder_bg_idx(g, g->folder_sel) : 0);
          emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
        }
        if (pressed & OTPV_BTN_CIRCLE) {
          if (g->folder_sel == back_row) {
            g->select_view = 0;
            g->genre_filter = -1;
            set_bg_genre(g, 0);
            emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
          } else if (g->folder_sel == random_row && g->song_count > 0) {
            unsigned h = (unsigned)(g->time_sec * 1000.0f) * 2654435761u ^ (unsigned)g->sel_song * 40503u;
            g->sel_song = (int)(h % (unsigned)g->song_count);
            clamp_course(g);
            g->select_view = 0;
            g->select_phase = 2;
            g->wheel_offset = g->cursor_offset = 0;
            g->diff_focus = course_slot(g);
            g->option_open = 0;
            emit(g, OTPV_ACT_SFX_OK, NULL, 0, NULL, 0, 0, 0, 0);
          } else if (genre_song_count(g, g->folder_sel) > 0) {
            g->genre_filter = g->folder_sel;
            for (int i = 0; i < g->song_count; ++i) {
              if (!strcmp(g->songs[i].genre, g->genre_names[g->genre_filter])) { g->sel_song = i; break; }
            }
            clamp_course(g);
            g->select_view = 0;
            g->wheel_offset = 0;
            set_bg_genre(g, folder_bg_idx(g, g->genre_filter));
            emit(g, OTPV_ACT_SFX_OK, NULL, 0, NULL, 0, 0, 0, 0);
          }
          return;
        }
        if (pressed & OTPV_BTN_CROSS) {
          g->select_view = 0;
          g->wheel_offset = 0;
          set_bg_genre(g, g->genre_filter >= 0 ? folder_bg_idx(g, g->genre_filter) : 0);
          emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
        }
        return;
      }
      int step = !!(pressed & (OTPV_BTN_DOWN | OTPV_BTN_RIGHT)) -
                 !!(pressed & (OTPV_BTN_UP | OTPV_BTN_LEFT));
      if (step && g->song_count > 1) {
        g->wheel_offset = fmaxf(-2, fminf(2,g->wheel_offset+step));
        if (g->genre_filter >= 0) {
          for (int k = 1; k <= g->song_count; ++k) {
            int cand = (g->sel_song + step * k + 6 * g->song_count) % g->song_count;
            if (!strcmp(g->songs[cand].genre, g->genre_names[g->genre_filter])) { g->sel_song = cand; break; }
          }
        } else {
          g->sel_song += step;
        }
        clamp_course(g);
        emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
      }
      if (pressed & OTPV_BTN_SELECT) {
        g->auto_play = !g->auto_play;
        emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
      }
      if ((pressed & OTPV_BTN_CIRCLE) && g->song_count > 0) {
        clamp_course(g);
        if (g->sel_course > 4) g->sel_course = 4;
        g->select_phase = 2;
        g->wheel_offset = g->cursor_offset = 0;
        g->diff_focus = course_slot(g);
        g->diff_ura_presses = 0;
        g->option_open = 0;
        emit(g, OTPV_ACT_SFX_OK, NULL, 0, NULL, 0, 0, 0, 0);
        return;
      }
      if (pressed & OTPV_BTN_CROSS) {
        if (g->genre_filter >= 0) {
          g->select_view = 1;
          g->genre_filter = -1;
          g->wheel_offset = 0;
          set_bg_genre(g, folder_bg_idx(g, g->folder_sel));
          emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
          return;
        }
        emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
        skin_jacket(NULL);
        skin_evict("song_select/");
        skin_evict("select_nijiiro/");
        skin_evict("global/course_guide/");
        g->screen = OTPV_SCREEN_ENTRY;
        g->time_sec = 0;
        return;
      }
      return;
    }
    // Phase 2: difficulty selector. OurTaikoPlay DifficultyCursor:
    // Back(-2) / Modifier(-1) / course cards (0..3); Oni and Ura share column 3.
    {
      const OtpvSongEntry* s = &g->songs[g->sel_song];
      const int from = course_slot(g);
      if (g->diff_focus < -2 || g->diff_focus > 3) g->diff_focus = from;

      if (g->option_open) {
        g->option_timer += dt_sec;
        if (pressed & OTPV_BTN_DOWN) {
          g->option_row = (g->option_row + 1) % 7;
          emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
        }
        if (pressed & OTPV_BTN_UP) {
          g->option_row = (g->option_row + 6) % 7;
          emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
        }
        if (pressed & OTPV_BTN_LEFT) change_option_value(g, -1);
        if (pressed & OTPV_BTN_RIGHT) change_option_value(g, +1);
        // OptionMenu.Confirm: don walks to the next row and closes after the last one.
        if (pressed & OTPV_BTN_CIRCLE) {
          emit(g, OTPV_ACT_SFX_OK, NULL, 0, NULL, 0, 0, 0, 0);
          if (++g->option_row >= 7) g->option_open = 0;
        }
        if (pressed & (OTPV_BTN_CROSS | OTPV_BTN_START)) {
          g->option_open = 0;
          emit(g, OTPV_ACT_SFX_CANCEL, NULL, 0, NULL, 0, 0, 0, 0);
        }
        return;
      }

      // D-pad: left/right move the cursor; up/down are the same convenience on cards.
      const int go_left = !!(pressed & (OTPV_BTN_LEFT | OTPV_BTN_UP));
      const int go_right = !!(pressed & (OTPV_BTN_RIGHT | OTPV_BTN_DOWN));
      if (go_left) {
        if (g->diff_focus == -2) {
          // Back stays Back, like DifficultyCursor.Left().
        } else if (g->diff_focus == -1) {
          g->diff_focus = -2;
          emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
        } else {
          int prev = -1;
          for (int sl = g->diff_focus - 1; sl >= 0; --sl)
            if (course_index_for_slot(s, sl, g->sel_course) >= 0) { prev = sl; break; }
          if (prev >= 0) {
            g->diff_focus = prev;
            g->sel_course = course_index_for_slot(s, prev, g->sel_course);
            emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
          } else {
            g->diff_focus = -1;
            emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
          }
        }
      } else if (go_right) {
        if (g->diff_focus == -2) {
          g->diff_focus = -1;
          emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
        } else if (g->diff_focus == -1) {
          int first = -1;
          for (int sl = 0; sl < 4; ++sl)
            if (course_index_for_slot(s, sl, g->sel_course) >= 0) { first = sl; break; }
          if (first >= 0) {
            g->diff_focus = first;
            g->sel_course = course_index_for_slot(s, first, g->sel_course);
            emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
          }
        } else if (g->diff_focus == 3 && course_has_id(s, 3) && course_has_id(s, 4)) {
          // DifficultyCursor.Right: the tenth right press on the shared column flips Ura.
          if (++g->diff_ura_presses >= 10) {
            g->diff_ura_presses = 0;
            toggle_ura_course(g);
            emit(g, OTPV_ACT_SFX_URA_SWITCH, NULL, 0, NULL, 0, 0, 0, 0);
          }
        } else {
          int next = -1;
          for (int sl = g->diff_focus + 1; sl < 4; ++sl)
            if (course_index_for_slot(s, sl, g->sel_course) >= 0) { next = sl; break; }
          if (next >= 0) {
            g->diff_focus = next;
            g->sel_course = course_index_for_slot(s, next, g->sel_course);
            emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
          }
        }
      }
      g->cursor_offset += from - course_slot(g);
      if (pressed & OTPV_BTN_SELECT) {
        g->auto_play = !g->auto_play;
        emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
      }
      if (pressed & OTPV_BTN_CIRCLE) {
        if (g->diff_focus == -2) {
          emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
          g->select_phase = 1;
          g->cursor_offset = g->wheel_offset = 0;
        } else if (g->diff_focus == -1) {
          g->option_open = 1;
          g->option_row = 0;
          g->option_timer = 0;
          emit(g, OTPV_ACT_SFX_OK, NULL, 0, NULL, 0, 0, 0, 0);
        } else {
          emit(g, OTPV_ACT_SFX_OK, NULL, 0, NULL, 0, 0, 0, 0);
          emit(g, OTPV_ACT_SFX_VOICE_START, NULL, 0, NULL, 0, 0, 0, 0);
          g->screen = OTPV_SCREEN_LOADING;
          g->loading_timer = 0.0f;
          g->loading_started = 0;
        }
        return;
      }
      if (pressed & OTPV_BTN_CROSS) {
        emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
        g->select_phase = 1;
        g->cursor_offset = g->wheel_offset = 0;
      }
      return;
    }
  }

  // ---------------------------------------------------------------- Song Loading Curtain
  if (g->screen == OTPV_SCREEN_LOADING) {
    g->loading_timer += dt_sec;
    // SongLoadingScene.minimumSeconds = 2: close (532 ms), park frame 55, then the play scene
    // opens the curtain (frames 60..109) over itself.
    if (g->loading_timer >= 2.0f) {
      start_song(g);
      if (g->screen == OTPV_SCREEN_PLAY) {
        g->intro_curtain = 1;
        g->intro_curtain_t = 0.0f;
      }
    }
    return;
  }

  if (g->screen == OTPV_SCREEN_RESULT) {
    g->end_timer += dt_sec;
    if (g->res_page_t < 1.0f) g->res_page_t = fminf(1.0f, g->res_page_t + dt_sec / 0.16f);
    if (pressed & (OTPV_BTN_LEFT | OTPV_BTN_RIGHT | OTPV_BTN_L | OTPV_BTN_R)) {
      g->res_page = !g->res_page;
      g->res_page_t = 0.0f;
      emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
      return;
    }
    if (pressed & (OTPV_BTN_CIRCLE | OTPV_BTN_CROSS | OTPV_BTN_START)) {
      skin_evict("result/");
      skin_evict("game/");  // result rank and soul icon
      g->screen = OTPV_SCREEN_SELECT;
      g->select_phase = 1;
      emit(g, OTPV_ACT_SFX_OK, NULL, 0, NULL, 0, 0, 0, 0);
    }
    return;
  }

// ---------------------------------------------------------------- Play
  if (g->ending_active) {
    g->ending_t += dt_sec;
    g->song_ms += dt_sec * 1000.0;
    drive_play_don(g);  // PlayScene.UpdateEnding: the play's visuals go on under the ending
    if (g->ending_t >= g->ending_duration) {
      g->ending_active = 0;
      finish_song(g);
    }
    return;
  }
  if (pressed & OTPV_BTN_START) {
    g->paused = !g->paused;
    g->pause_sel = 0;
    g->paused_t = 0.0f;
    emit(g, g->paused ? OTPV_ACT_PAUSE_SONG : OTPV_ACT_RESUME_SONG, NULL, 0, NULL, 0, 0, 0, 0);
    emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
    return;
  }

  if (g->paused) {
    g->paused_t = fminf(0.18f, g->paused_t + dt_sec);
    if (pressed & OTPV_BTN_UP) {
      g->pause_sel = (g->pause_sel + 3) % 4;
      emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
    }
    if (pressed & OTPV_BTN_DOWN) {
      g->pause_sel = (g->pause_sel + 1) % 4;
      emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
    }
    if (pressed & OTPV_BTN_CROSS) {
      g->paused = 0;
      emit(g, OTPV_ACT_RESUME_SONG, NULL, 0, NULL, 0, 0, 0, 0);
    }
    if (pressed & OTPV_BTN_CIRCLE) {
      if (g->pause_sel == 0) {
        g->paused = 0;
        emit(g, OTPV_ACT_RESUME_SONG, NULL, 0, NULL, 0, 0, 0, 0);
      } else if (g->pause_sel == 1) {
        start_song(g);
      } else if (g->pause_sel == 2) {
        g->practice_mode = !g->practice_mode;
        start_song(g);
      } else {
        emit(g, OTPV_ACT_STOP_SONG, NULL, 0, NULL, 0, 0, 0, 0);
        g->screen = OTPV_SCREEN_SELECT;
      g->select_phase = 1;

      }
    }
    return;
  }

  if (pressed & OTPV_BTN_SELECT) {
    g->auto_play = !g->auto_play;
    emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
  }

  // Advance song clock
  double previous_ms = g->song_ms;
  if (use_external_clock) g->song_ms = external_song_ms;
  else g->song_ms += (double)dt_sec * 1000.0;
  float elapsed = (float)fmax(0, (g->song_ms-previous_ms)/1000.0);
  g->landed_timer = fmaxf(0, g->landed_timer-elapsed);
  for (int i=0; i<FLY_COUNT(g); ++i) {
    OtpvFlyNote* f = &g->fly_notes[(g->fly_next+i)%FLY_COUNT(g)];
    if (!f->active) continue;
    f->age += elapsed;
    if (f->age >= ARC_SECONDS) {
      f->active = 0;
      g->landed_kind = f->kind;
      g->landed_timer = .383f - (f->age-ARC_SECONDS);
    }
  }

  // Track current BPM & GOGO state
  g->gogo_active = branch_gogo_at(&g->chart, g->song_ms);
  g->cur_bpm = branch_bpm_at(&g->chart, g->song_ms);
  if (g->gogo_active && !g->prev_gogo) g->gogo_timer = 0.0f;
  if (g->gogo_timer >= 0.0f) g->gogo_timer += dt_sec;  // let entry fireworks finish
  g->prev_gogo = g->gogo_active;

  drive_play_don(g);

  // StageBandView.fade = 0.25 s: the clear header clip ramps in/out linearly around the clear
  // line (SoulGauge.IsClear is not latched, so the gauge may dip back under it).
  {
    const float target = (g->gauge >= (float)clear_cells(g) * 200.0f) ? 1.0f : 0.0f;
    const float step = dt_sec / 0.25f;
    if (g->stage_clear_alpha < target) g->stage_clear_alpha = fminf(target, g->stage_clear_alpha + step);
    else if (g->stage_clear_alpha > target) g->stage_clear_alpha = fmaxf(target, g->stage_clear_alpha - step);
  }

  // Subtle metronome click when no BGM OGG is loaded
  if (g->cur_bpm > 20.0) {
    const double beat_ms = 60000.0 / g->cur_bpm;
    const int beat_idx = (int)floor(g->song_ms / beat_ms);
    if (beat_idx != g->last_beat_idx && g->song_ms <= g->chart.duration_ms + 500.0) {
      g->last_beat_idx = beat_idx;
      if (beat_idx >= 0) {
        emit(g, (beat_idx % 4 == 0) ? OTPV_ACT_SFX_TICK_BAR : OTPV_ACT_SFX_TICK,
             NULL, 0, NULL, 0, 0, 0, 0);
      }
    }
  }

  play_advance(g);

  // Drum input (Type A Taiko V Version style: L/R/UP/TRI = Ka, LEFT/DOWN/RIGHT/SQ/X/O = Don).
  // PlayerLane.HitFirstDrumPress: a frame judges one press, later ones in it are dropped.
  if (!g->auto_play) {
    // The exception is the other colour when the first left a Kadon waiting for it.
    const unsigned ka_l = OTPV_BTN_L | OTPV_BTN_UP, ka_r = OTPV_BTN_R | OTPV_BTN_TRI;
    const unsigned don_l = OTPV_BTN_LEFT | OTPV_BTN_DOWN | OTPV_BTN_RIGHT;
    const unsigned don_r = OTPV_BTN_SQUARE | OTPV_BTN_CROSS | OTPV_BTN_CIRCLE;
    if (pressed & (ka_l | ka_r)) {
      handle_drum_hit(g, 1, !(pressed & ka_l));
      if ((pressed & (don_l | don_r)) && kadon_waits(g, g->kadon_waiting) && g->kadon_first_ka)
        handle_drum_hit(g, 0, !(pressed & don_l));
    } else if (pressed & (don_l | don_r)) {
      handle_drum_hit(g, 0, !(pressed & don_l));
    }
  } else {
    // Autoplay rolls at ~15/s
    static double auto_roll_acc = 0.0;
    auto_roll_acc += dt_sec;
    for (int i = 0; i < g->chart.note_count && g->chart.notes[i].time_ms <= g->song_ms; ++i) {
      OtpvNote* n = &g->chart.notes[i];
      if (!note_is_long(n) || g->song_ms > n->end_ms || !note_pending(g, n)) continue;
      const int balloon = n->kind == OTPV_NOTE_BALLOON || n->kind == OTPV_NOTE_KUSUDAMA;
      if (auto_roll_acc < (balloon ? 0.055 : 0.065)) continue;
      auto_roll_acc = 0.0;
      drum_feedback(g, 0, n->roll_hits & 1);
      hit_long(g, n, 0);
    }
  }
  drive_branch_lane(g);

  // SongEnd (SongEnd.Of): last note/roll end + 2 s, then EndingView's clip precedes Result.
  if (g->song_ms > g->chart.duration_ms + 2000.0) {
    g->res_clear = g->gauge >= clear_cells(g) * 200;
    if (g->res_clear && g->bad == 0 && g->mines == 0 && g->ok == 0 && g->good > 0) g->res_crown = 3;
    else if (g->res_clear && g->bad == 0 && g->mines == 0 && g->good + g->ok > 0) g->res_crown = 2;
    else if (g->res_clear) g->res_crown = 1;
    else g->res_crown = 0;
    g->res_rank = score_rank_from_kiwami(g->score, g->kiwami_threshold);
    g->ending_crown = g->res_crown;
    g->ending_duration = (g->ending_crown >= 2) ? 5.4166665f : 3.0f;
    g->ending_active = 1;
    don3d_ending(g->res_clear, g->bad);
    g->ending_t = 0.0f;
    if (g->ending_crown == 0) emit(g, OTPV_ACT_SFX_ENDING_FAIL, NULL, 0, NULL, 0, 0, 0, 0);
    else if (g->ending_crown == 1) emit(g, OTPV_ACT_SFX_ENDING_CLEAR, NULL, 0, NULL, 0, 0, 0, 0);
    else if (g->ending_crown == 2) emit(g, OTPV_ACT_SFX_ENDING_FULLCOMBO, NULL, 0, NULL, 0, 0, 0, 0);
    else emit(g, OTPV_ACT_SFX_ENDING_DONDERFUL, NULL, 0, NULL, 0, 0, 0, 0);
  }
}

void game_update(OtpvGame* g, float dt_sec, double external_song_ms, int use_external_clock,
                 uint32_t pressed) {
  if (dt_sec > 0.05f) dt_sec = 0.05f;
  update_screen(g, dt_sec, external_song_ms, use_external_clock, pressed);
  drive_menu_don(g, dt_sec);
}

// Touch on the difficulty selector (OurTaikoPlay SongSelectManager.SelectCourse /
// SwitchUra): tapping a button or card selects it, tapping the current one confirms it.
// Coordinates are design pixels (1920x1080); main_vita maps the front touch panel's report.
void game_touch(OtpvGame* g, int x, int y) {
  if (!g || g->screen != OTPV_SCREEN_SELECT || g->select_phase != 2 || g->option_open) return;
  if (g->song_count <= 0) return;
  const OtpvSongEntry* s = &g->songs[g->sel_song];
  const int from = course_slot(g);

  if (x >= 376 && x < 504 && y >= 398 && y < 526) {
    if (g->diff_focus == -2) {
      emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
      g->select_phase = 1;
      g->cursor_offset = g->wheel_offset = 0;
    } else {
      g->diff_focus = -2;
      emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
    }
    return;
  }
  if (x >= 508 && x < 636 && y >= 398 && y < 526) {
    if (g->diff_focus == -1) {
      g->option_open = 1;
      g->option_row = 0;
      g->option_timer = 0;
      emit(g, OTPV_ACT_SFX_OK, NULL, 0, NULL, 0, 0, 0, 0);
    } else {
      g->diff_focus = -1;
      emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
    }
    return;
  }
  if (course_has_id(s, 3) && course_has_id(s, 4) && x >= 1296 && x < 1484 && y >= 777 && y < 823) {
    toggle_ura_course(g);
    g->diff_focus = 3;
    g->diff_ura_presses = 0;
    g->cursor_offset += from - course_slot(g);
    emit(g, OTPV_ACT_SFX_URA_SWITCH, NULL, 0, NULL, 0, 0, 0, 0);
    return;
  }
  for (int slot = 0; slot < 4; ++slot) {
    const float cx = 745.0f + (float)slot * 215.0f;
    if (x >= cx - 100.0f && x < cx + 100.0f && y >= 403 && y < 763) {
      int idx = course_index_for_slot(s, slot, g->sel_course);
      if (idx < 0) return;
      if (g->diff_focus == slot) {
        emit(g, OTPV_ACT_SFX_OK, NULL, 0, NULL, 0, 0, 0, 0);
        start_song(g);
      } else {
        g->diff_focus = slot;
        g->sel_course = idx;
        g->cursor_offset += from - course_slot(g);
        emit(g, OTPV_ACT_SFX_MOVE, NULL, 0, NULL, 0, 0, 0, 0);
      }
      return;
    }
  }
}

// ================================================================ RENDERING
//
// Every screen is composed from the OTPlayNijiiroSkin pictures (the skin OurTaikoPlay ships as
// its DefaultSkin submodule) with OurTaikoPlay's 1920x1080 design coordinates: x*0.5 and
// y*0.5+2 map the design onto the Vita's 960x544 display.

#include "skin.h"

#define DSX(x) ((x) * 0.5f)
#define DSY(y) ((y) * 0.5f + 2.0f)
#define DSW(w) ((w) * 0.5f)
#define DSH(h) ((h) * 0.5f)
#define WHITE 0xFFFFFFFFu

static const char* const LANE_BG = "game/lane/lane_background.png";
static const char* const LANE_COVER = "game/lane/1p_lane_cover.png";
static const char* const NOTES_ATLAS = "game/notes/notes_atlas.png";

typedef struct {
  const char* name;
  float x, y, w, h;
} SpriteRect;

// notes/notes_atlas.png.meta (Unity sprite rects, top-left origin, texture 576x2504)
static const SpriteRect NOTE_SPRITES[] = {
    {"Note1", 0, 200, 192, 192},       {"Note2", 0, 392, 192, 192},
    {"Note3", 0, 584, 192, 192},       {"Note4", 0, 776, 192, 192},
    {"Note5", 0, 968, 192, 192},       {"Note6", 0, 1160, 192, 192},
    {"Note7", 0, 1352, 192, 192},      {"Note9", 0, 1736, 192, 192},
    {"Note12", 192, 1544, 192, 192},   {"Note16", 384, 584, 192, 192},
    {"BalloonTail", 0, 1928, 192, 192},
    {"RollBodyBig", 72, 1544, 72, 192},{"RollBodySmall", 0, 1544, 72, 192},
    {"RollTailBig", 0, 2312, 120, 192}, {"RollTailSmall", 0, 2120, 80, 192},
    {"Note1Alternate", 192, 200, 192, 192}, {"Note2Alternate", 192, 392, 192, 192},
    {"Note3Alternate", 192, 584, 192, 192}, {"Note4Alternate", 192, 776, 192, 192},
    {"Note5Alternate", 192, 968, 192, 192}, {"Note6Alternate", 192, 1160, 192, 192},
    {"Note7Alternate", 192, 1352, 192, 192}, {"Note12Alternate", 384, 1544, 192, 192},
    {"Note16Alternate", 384, 776, 192, 192},
    {"Note1Angry", 384, 200, 192, 192}, {"Note2Angry", 384, 392, 192, 192},
    {"Note5Angry", 384, 968, 192, 192}, {"Note7Angry", 384, 1352, 192, 192},
};

static const SpriteRect* note_sprite(const char* name);

// NoteLaneRenderer.HeadSprite: Rest and Closed both draw the kind's base sprite; Open draws the
// alternate; Angry draws the angry face, falling back to the alternate when the kind has none.
// The big notes and the Kadon rest open-mouthed (RestsOpen): only Closed draws their alternate.
static const char* face_sprite(const char* base, int face, int rests_open) {
  static char buf[40];
  if (rests_open) {
    if (face != 3) return base;
    snprintf(buf, sizeof buf, "%sAlternate", base);
    return note_sprite(buf) ? buf : base;
  }
  if (face == 2) {
    snprintf(buf, sizeof buf, "%sAngry", base);
    if (note_sprite(buf)) return buf;
  }
  if (face == 1 || face == 2) {
    snprintf(buf, sizeof buf, "%sAlternate", base);
    if (note_sprite(buf)) return buf;
  }
  return base;
}

// Effects.stretch / TextStretch.anim.
static float text_stretch(float t) {
  if (t < 0.0f) return 0.0f;
  if (t < 0.05f) return 2.0f + t * 200.0f;
  if (t < 0.166f) return 10.0f - 2.0f * floorf((t - 0.05f) / 0.01657f);
  return 0.0f;
}

static const SpriteRect* note_sprite(const char* name) {
  for (unsigned i = 0; i < sizeof(NOTE_SPRITES) / sizeof(NOTE_SPRITES[0]); ++i) {
    if (strcmp(NOTE_SPRITES[i].name, name) == 0) return &NOTE_SPRITES[i];
  }
  return NULL;
}

static void dtex(const char* rel, float x, float y) {
  GfxTexture* t = skin_get(rel);
  if (!t) return;
  gfx_texture_draw(t, DSX(x), DSY(y), DSW((float)gfx_texture_width(t)),
                   DSH((float)gfx_texture_height(t)), WHITE);
}

static void dtex_r(const char* rel, float x, float y, float w, float h) {
  GfxTexture* t = skin_get(rel);
  if (!t) return;
  gfx_texture_draw(t, DSX(x), DSY(y), DSW(w), DSH(h), WHITE);
}

static void dtex_uv(const char* rel, float sx, float sy, float sw, float sh, float x, float y,
                    float w, float h, uint32_t tint) {
  GfxTexture* t = skin_get(rel);
  if (!t) return;
  gfx_texture_draw_uv(t, sx, sy, sw, sh, DSX(x), DSY(y), DSW(w), DSH(h), tint);
}

static void atlas_sprite(const char* sheet, const char* name, float x, float y, uint32_t tint) {
  const SpriteRect* r = note_sprite(name);
  if (!r) return;
  dtex_uv(sheet, r->x, r->y, r->w, r->h, x, y, r->w, r->h, tint);
}

// Text placed in design pixels; `size` is the design font size (cap height ~ 0.75*size).
static void dtext(float x, float y, uint32_t col, uint32_t shadow, float size, int align,
                  const char* s) {
  if (!s || !*s) return;
  const float sc = size / 36.0f;
  if (align == 1) {
    gfx_text_center_shadow(DSX(x), DSY(y), col, shadow, sc, s);
  } else if (align == 2) {
    const float w = gfx_text_width(sc, s);
    gfx_text_shadow(DSX(x) - w, DSY(y), col, shadow, sc, s);
  } else {
    gfx_text_shadow(DSX(x), DSY(y), col, shadow, sc, s);
  }
}

// Digits from a strip of ten equal cells (x*10 in the texture).
static void ddigits(const char* sheet, int value, float left0, float top, float cell_w,
                    float cell_h, float pitch, uint32_t tint) {
  GfxTexture* t = skin_get(sheet);
  if (!t) return;
  char buf[16];
  snprintf(buf, sizeof buf, "%d", value < 0 ? 0 : value);
  const int n = (int)strlen(buf);
  for (int i = 0; i < n; ++i) {
    const int d = buf[i] - '0';
    gfx_texture_draw_uv(t, (float)d * (float)gfx_texture_width(t) / 10.0f, 0.0f,
                        (float)gfx_texture_width(t) / 10.0f, (float)gfx_texture_height(t),
                        DSX(left0 + (float)i * pitch), DSY(top), DSW(cell_w), DSH(cell_h), tint);
  }
}

// ---------------------------------------------------------------- Entry
static void sel_tex(const char* rel, float x, float y, float w, float h, uint32_t tint);
static void sel_text_c(float,float,float,uint32_t,int,int,const char*);
static void sel_text_fit(float,float,float,float,uint32_t,int,int,const char*);
static float anim_curve(const float (*pts)[2], int count, float t);
static const char* visible_subtitle(const char* s) {
  return s && ((s[0]=='-' && s[1]=='-') || (s[0]=='+' && s[1]=='+')) ? s+2 : s;
}
static void player_tag(float x, float y) {
  gfx_round_rect(DSX(x),DSY(y),161,37,18,OTPV_RGB(0,0,0));
  gfx_round_rect(DSX(x+6),DSY(y+6),155,31,15,WHITE);
  gfx_circle(DSX(x+37),DSY(y+37),15,OTPV_RGB(185,52,26));
  sel_text_c(x+37,y+37,25,WHITE,1,GFX_FONT_UI,"1P");
  sel_text_c(x+186,y+37,34,WHITE,1,GFX_FONT_TITLE,"Don-chan");
}
static void drum_hint(int active) {
  gfx_round_rect(-22,21,168,125,18,WHITE);
  if (active) {
    dtex_r("select_nijiiro/pc_drum.png",52,67,230,191);
    gfx_round_rect(38,118,92,23,11,OTPV_RGB(0,0,0));
    gfx_round_rect(40,120,88,19,9,WHITE);
    sel_text_c(168,253,28,OTPV_RGB(0,0,0),0,GFX_FONT_UI,"确定");
  }
  else dtex_r("select_nijiiro/pc_drum_idle.png",86,68,162,188);
}
static void render_entry(const OtpvGame* g) {
  dtex_r("entry/background/bg.png", 0, 0, 1920, 1080);
  // EntryBackground: street-light flash for 19 frames, two lantern glows, four twinkles.
  if (g->time_sec < 0.316f) {
    const uint32_t a = (uint32_t)((1.0f - g->time_sec / 0.316f) * 255.0f);
    dtex_uv("entry/background/street_lit.png", 0, 0, 1920, 1080, 0, 0, 1920, 1080,
            OTPV_RGBA(255, 255, 255, a));
  }
  {
    const float t = g->time_sec;
    const float ef = fmodf(t * 60.0f, 359.0f);
    // entry_bg.txt #16@3/#14@0: lantern glow pulses 1.0 -> 0.5 -> 1.0 every 120 frames.
    static const float glow_keys[4][2] = {{0, 1.0f}, {60, 0.5f}, {119, 1.0f}, {120, 1.0f}};
    static const float glow_c[2][2] = {{294.5f, 350.0f}, {1625.5f, 398.0f}};
    const uint32_t ga = (uint32_t)(anim_curve(glow_keys, 4, fmodf(ef, 120.0f)) * 255.0f);
    for (int i = 0; i < 2; ++i) {
      char gp[64];
      snprintf(gp, sizeof gp, "entry/background/glow/%d.png", i);
      dtex_uv(gp, 0, 0, 589, 328, glow_c[i][0] - 294.5f, glow_c[i][1] - 164.0f, 589, 328,
              OTPV_RGBA(255, 255, 255, ga));
    }
    // entry_bg.txt twinkle tracks (normal alpha per Entry.unity m_Material=0).
    static const float tw_c[4][2] = {{1366, 38}, {756, 196}, {386, 72}, {1108, 284}};
    static const float tw_start[4] = {0.0f, 120.0f, 90.0f, 219.0f};
    static const float tw_base_s[4] = {1.0f, 0.5f, 1.0f, 0.5f};
    for (int i = 0; i < 4; ++i) {
      const float age = ef - tw_start[i];
      if (age < 0.0f || age > 119.0f) continue;
      const float sx = tw_base_s[i] * (0.5f + age / 119.0f);
      const float a = age < 30.0f ? (age / 30.0f) : (1.0f - (age - 30.0f) / 89.0f);
      if (a <= 0.004f) continue;
      const float side = 360.0f * sx;
      char tp[64];
      snprintf(tp, sizeof tp, "entry/background/twinkle/%d.png", i & 1);
      dtex_uv(tp, 0, 0, 360, 360, tw_c[i][0] - side * 0.5f, tw_c[i][1] - side * 0.5f, side,
              side, OTPV_RGBA(255, 255, 255, (uint32_t)(a * 255.0f)));
    }
  }
  if (!g->entry_joined) {
    drum_hint(1);
    // Entry.unity Credit: left-aligned Label, centred Message, both at 56px.
    // EntryCredit.ShowWaiting: credit_flash stays hidden until join/decide.
    gfx_set_font(GFX_FONT_TITLE);
    for (int i=0; i<2; ++i) {
      float y = 504 + 176*i;
      dtex_r("entry/side_select/credit_pill.png",380,y-100,1160,200);
      const char* label = i ? "双人游玩" : "单人游玩";
      const char* prompt = "敲击太鼓开始！";
      float sc = 56.f/36;
      gfx_text(DSX(517),DSY(y-28),OTPV_RGB(0,0,0),sc,label);
      gfx_text(DSX(519),DSY(y-28),OTPV_RGB(0,0,0),sc,label);
      float x = DSX(1150)-gfx_text_width(sc,prompt)*.5f;
      for (int j=0; j<8; ++j) {
        float a = j*.78539816f;
        gfx_text(x+3*cosf(a),DSY(y-28)+3*sinf(a),OTPV_RGB(0,0,0),sc,prompt);
      }
      gfx_text(x,DSY(y-28),WHITE,sc,prompt);
    }
    gfx_set_font(GFX_FONT_UI);
    return;
  }

  // Entry.unity: Closed/Open are states of one board, not separate modes.
  float t = fminf(1, g->time_sec / .3f);
  float open = t*t*(3-2*t);
  float h = 160+300*open;
  if (open < .18f) sel_tex("entry/mode_select/box/1.png",380,305,1160,460,
                            OTPV_RGBA(255,255,255,(uint32_t)(255*(1-open/.18f))));
  uint32_t pulse = (uint32_t)(open*(196 + 58*sinf(g->time_sec*5)));
  sel_tex("entry/mode_select/box_highlight_center.png",380,535-h/2,1160,h,
          OTPV_RGBA(255,255,255,pulse));
  sel_tex("entry/mode_select/box/0.png",380,535-h/2,1160,h,
          OTPV_RGBA(255,255,255,(uint32_t)(255*open)));
  gfx_set_font(GFX_FONT_TITLE);
  dtext(960, 493-101*open, WHITE, OTPV_RGB(140, 26, 56), 80, 1,
        g->entry_auto_mode ? "自动演奏" : "演奏游戏");
  gfx_set_font(GFX_FONT_UI);
  if (open > .8f) {
    dtext(960,544,WHITE,OTPV_RGB(133,30,58),40,1,"自由选择喜欢的歌曲");
    dtext(960,597,WHITE,OTPV_RGB(133,30,58),40,1,"和难度来游玩！");
  }
  // Entry.unity Nameplate (14,910) 408x96; EntryDons stands the Don above everything on the Stage.
  player_tag(57, 921);
  don3d_draw();
}

// ---------------------------------------------------------------- Song Select
static void sel_uv(const char* rel, float u0, float v0, float u1, float v1, float x, float y,
                   float w, float h, uint32_t tint) {
  GfxTexture* t = skin_get(rel);
  if (!t) return;
  const float tw = (float)gfx_texture_width(t), th = (float)gfx_texture_height(t);
  gfx_texture_draw_uv(t, u0 * tw, v0 * th, (u1 - u0) * tw, (v1 - v0) * th, DSX(x), DSY(y),
                      DSW(w), DSH(h), tint);
}

static void sel_tex(const char* rel, float x, float y, float w, float h, uint32_t tint) {
  sel_uv(rel, 0.0f, 0.0f, 1.0f, 1.0f, x, y, w, h, tint);
}

static void sel_text_c(float cx, float cy, float size, uint32_t col, int outline, int face,
                       const char* s) {
  if (!s || !*s) return;
  gfx_set_font(face);
  const float sc = size / 36.0f;
  const float w = gfx_text_width(sc, s);
  const float x = DSX(cx) - w * 0.5f;
  const float y = DSY(cy) - size * 0.25f;
  if (outline) {
    const uint32_t black = OTPV_RGB(0, 0, 0);
    float r = size >= 45 ? 2.5f : size >= 28 ? 1.7f : 1.f;
    for (int i=0; i<8; ++i) {
      float a = i*.78539816f;
      gfx_text(x+r*cosf(a),y+r*sinf(a),black,sc,s);
    }
  }
  gfx_text(x, y, col, sc, s);
  gfx_set_font(GFX_FONT_UI);
}

static void sel_text_fit(float cx, float cy, float size, float max_w, uint32_t col, int outline,
                         int face, const char* s) {
  if (!s || !*s) return;
  gfx_set_font(face);
  const float sc = size / 36.0f;
  const float w_design = gfx_text_width(sc, s) * 2.0f;
  if (w_design > max_w && w_design > 0.0f) size *= max_w / w_design;
  gfx_set_font(GFX_FONT_UI);
  sel_text_c(cx, cy, size, col, outline, face, s);
}

static void sel_nineslice(const char* rel, float x, float y, float w, float h, float border,
                          float tw, float th) {
  GfxTexture* t = skin_get(rel);
  if (!t) return;
  const float W = (float)gfx_texture_width(t), H = (float)gfx_texture_height(t);
  const float sx = border / tw, sy = border / th;
  const float xs[4] = {x, x + border, x + w - border, x + w};
  const float ys[4] = {y, y + border, y + h - border, y + h};
  const float us[4] = {0.0f, sx, 1.0f - sx, 1.0f};
  const float vs[4] = {0.0f, sy, 1.0f - sy, 1.0f};
  for (int cy = 0; cy < 3; ++cy) {
    for (int cx = 0; cx < 3; ++cx) {
      const float qw = xs[cx + 1] - xs[cx], qh = ys[cy + 1] - ys[cy];
      if (qw <= 0.0f || qh <= 0.0f) continue;
      gfx_texture_draw_uv(t, us[cx] * W, vs[cy] * H, (us[cx + 1] - us[cx]) * W,
                          (vs[cy + 1] - vs[cy]) * H, DSX(xs[cx]), DSY(ys[cy]), DSW(qw), DSH(qh),
                          WHITE);
    }
  }
}

static void sel_vslice(const char* rel, float x, float y, float w, float h, float border,
                       float design_h) {
  GfxTexture* t = skin_get(rel);
  if (!t || design_h <= 0.0f) return;
  const float W = (float)gfx_texture_width(t), H = (float)gfx_texture_height(t);
  const float b = border * (H / design_h);
  const float mid_h = h - border * 2.0f;
  gfx_texture_draw_uv(t, 0.0f, 0.0f, W, b, DSX(x), DSY(y), DSW(w), DSH(border), WHITE);
  if (mid_h > 0.0f) {
    gfx_texture_draw_uv(t, 0.0f, b, W, H - b * 2.0f, DSX(x), DSY(y + border), DSW(w),
                        DSH(mid_h), WHITE);
  }
  gfx_texture_draw_uv(t, 0.0f, H - b, W, b, DSX(x), DSY(y + h - border), DSW(w), DSH(border),
                      WHITE);
}

static void sel_flip(const char* rel, float x, float y, float w, float h, int flip_x,
                     uint32_t tint) {
  GfxTexture* t = skin_get(rel);
  if (!t) return;
  const float W = (float)gfx_texture_width(t), H = (float)gfx_texture_height(t);
  gfx_texture_draw_uv(t, flip_x ? W : 0.0f, 0.0f, flip_x ? -W : W, H, DSX(x), DSY(y), DSW(w),
                      DSH(h), tint);
}

#define SEL "select_nijiiro/"

static int song_has_course_id(const OtpvSongEntry* s, int course_id) {
  for (int j = 0; j < s->num_courses; ++j) {
    if (s->courses[j].course_id == course_id) return 1;
  }
  return 0;
}

static void draw_score_table(const OtpvGame* g, int id) {
  GfxTexture* sheet = skin_get("song_select/score_table/score_table.png");
  if (!sheet) return;
  const float sx = (float)gfx_texture_width(sheet) / 1924.0f;
  const float sy = (float)gfx_texture_height(sheet) / 852.0f;
  // Upstream defaults to Oni+Ura combined board (index 5) on Oni/Ura charts.
  const int board = (id >= 3) ? 5 : id;
  const float bx = 26.0f, by = 317.0f;
  const float fade = g->score_table_fade <= 0.0f ? 1.0f : fminf(1.0f, g->score_table_fade);
  const uint32_t st_tint = OTPV_RGBA(255, 255, 255, (uint32_t)(fade * 255.0f));
  gfx_texture_draw_uv(sheet, (2.0f + 640.0f * (board % 3)) * sx,
                      (2.0f + 376.0f * (board / 3)) * sy, 636.0f * sx, 372.0f * sy, DSX(bx),
                      DSY(by), DSW(318.0f), DSH(186.0f), st_tint);

  // ScoreTableView.Count order: Kiwami(7), Gold(4), Pink(5), Purple(6), White(1), Bronze(2), Silver(3),
  // Clear(1), FullCombo(2), Donderful(3).
  static const int rank_slot[8] = {-1, 4, 5, 6, 1, 2, 3, 0};
  int tally[10] = {0};
  for (int j = 0; j < g->song_count; ++j) {
    const OtpvSongEntry* it = &g->songs[j];
    for (int k = 0; k < it->num_courses; ++k) {
      const OtpvCourseInfo* ci = &it->courses[k];
      int match = (board == 5) ? (ci->course_id == 3 || ci->course_id == 4) : (ci->course_id == id);
      if (!match) continue;
      if (ci->best_rank >= 1 && ci->best_rank <= 7) ++tally[rank_slot[ci->best_rank]];
      if (ci->best_crown >= 1 && ci->best_crown <= 3) ++tally[6 + ci->best_crown];
    }
  }

  static const float sparkle[2][2] = {{197.0f, 22.0f}, {250.0f, 51.0f}};
  gfx_set_blend(GFX_BLEND_ADD);
  for (int i = 0; i < 2; ++i) {
    const float sp = 0.55f + 0.45f * sinf(g->time_sec * 4.5f + i * 2.2f);
    gfx_texture_draw_uv(sheet, (2.0f + 100.0f * 10) * sx, 754.0f * sy, 96.0f * sx, 96.0f * sy,
                        DSX(bx + sparkle[i][0] - 24.0f), DSY(by + sparkle[i][1] - 24.0f),
                        DSW(48.0f), DSH(48.0f), OTPV_RGBA(255, 255, 255, (uint32_t)(fade * sp * 255.0f)));
  }
  gfx_set_blend(GFX_BLEND_ALPHA);
  static const float icon_at[10][2] = {
      {224.0f, 36.0f}, {39.0f, 74.0f},  {132.0f, 74.0f},  {225.0f, 72.0f},  {39.0f, 111.0f},
      {131.0f, 112.0f}, {224.0f, 112.0f}, {39.0f, 149.0f}, {132.0f, 149.0f}, {224.0f, 149.0f}};
  for (int i = 0; i < 10; ++i) {
    gfx_texture_draw_uv(sheet, (2.0f + 100.0f * i) * sx, 754.0f * sy, 96.0f * sx, 96.0f * sy,
                        DSX(bx + icon_at[i][0] - 24.0f), DSY(by + icon_at[i][1] - 24.0f),
                        DSW(48.0f), DSH(48.0f), st_tint);
  }

  static const float col_x[3] = {82.5f, 173.5f, 272.5f};
  static const float row_y[4] = {34.0f, 73.0f, 111.0f, 154.5f};
  static const int cells[10][2] = {{2, 0}, {0, 1}, {1, 1}, {2, 1}, {0, 2},
                                   {1, 2}, {2, 2}, {0, 3}, {1, 3}, {2, 3}};
  GfxTexture* nums = skin_get("game/lane/score_number.png");
  if (!nums) return;
  const float dh = 30.0f, dw = 56.0f * dh / 64.0f, pitch = dh * 30.0f / 64.0f;
  const float ncw = (float)gfx_texture_width(nums) / 10.0f;
  const float nch = (float)gfx_texture_height(nums);
  for (int i = 0; i < 10; ++i) {
    char buf[16];
    const int n = snprintf(buf, sizeof buf, "%d", tally[i]);
    const float cx = bx + col_x[cells[i][0]];
    const float cy = by + row_y[cells[i][1]];
    const float first = -(float)(n - 1) * 0.5f * pitch;
    for (int k = 0; k < n; ++k) {
      const int d = buf[k] - '0';
      gfx_texture_draw_uv(nums, (float)d * ncw, 0.0f, ncw, nch,
                          DSX(cx + first + (float)k * pitch - dw * 0.5f), DSY(cy - dh * 0.5f),
                          DSW(dw), DSH(dh), st_tint);
    }
  }
}

static void draw_course_guide(float t) {
  const float cx = 960.0f, cy = 978.0f;
  const float phase = fmodf(t, 1.4f);
  const int right_ka = phase >= 0.7f;
  const int ka_down = (phase < 0.22f) || (phase >= 0.7f && phase < 0.92f);
  const int don_down = (phase >= 0.35f && phase < 0.57f) || (phase >= 1.05f && phase < 1.27f);
  dtex_r("global/course_guide/panel.png", cx - 186.0f, cy - 48.0f, 372.0f, 96.0f);
  // Left drum: alternating left/right ka rim taps -> 选择
  dtex_r("global/course_guide/drum.png", cx - 172.0f, cy - 48.0f, 96.0f, 96.0f);
  if (ka_down) {
    if (!right_ka) dtex_r("global/course_guide/rim_sharp.png", cx - 172.0f, cy - 40.0f, 48.0f, 80.0f);
    else sel_flip("global/course_guide/rim_sharp.png", cx - 124.0f, cy - 40.0f, 48.0f, 80.0f, 1, WHITE);
  }
  const char* lstick = (!right_ka && ka_down) ? "global/course_guide/stick_drop.png" : "global/course_guide/stick_lift.png";
  const char* rstick = (right_ka && ka_down) ? "global/course_guide/stick_drop.png" : "global/course_guide/stick_lift.png";
  dtex_r(lstick, cx - 172.0f, cy - 46.0f, 24.0f, 64.0f);
  sel_flip(rstick, cx - 100.0f, cy - 46.0f, 24.0f, 64.0f, 1, WHITE);
  sel_text_c(cx - 50.0f, cy + 2.0f, 28.0f, OTPV_RGB(30, 30, 30), 0, GFX_FONT_UI, "选择");
  // Right drum: double don face taps -> 确定
  dtex_r("global/course_guide/drum.png", cx + 6.0f, cy - 48.0f, 96.0f, 96.0f);
  const char* dstick = don_down ? "global/course_guide/stick_drop.png" : "global/course_guide/stick_lift.png";
  dtex_r(dstick, cx + 26.0f, cy - (don_down ? 28.0f : 38.0f), 24.0f, 64.0f);
  sel_flip(dstick, cx + 58.0f, cy - (don_down ? 28.0f : 38.0f), 24.0f, 64.0f, 1, WHITE);
  sel_text_c(cx + 128.0f, cy + 2.0f, 28.0f, OTPV_RGB(30, 30, 30), 0, GFX_FONT_UI, "确定");
}

static void draw_song_board_crown(const OtpvSongEntry* it, float cx, float y, float expand) {
  int best_crown = 0, best_id = 0;
  for (int j = 0; j < it->num_courses; ++j) {
    const OtpvCourseInfo* ci = &it->courses[j];
    if (ci->best_crown > 0 && (ci->best_crown > best_crown ||
        (ci->best_crown == best_crown && ci->course_id > best_id))) {
      best_crown = ci->best_crown;
      best_id = ci->course_id;
    }
  }
  if (best_crown < 1 || best_crown > 3 || best_id < 0 || best_id > 4) return;
  const char* dir = (best_crown == 3) ? "crown_dfc" : (best_crown == 2) ? "crown_fc" : "crown_clear";
  char path[96];
  snprintf(path, sizeof path, "song_select/yellow_box/%s/%d.png", dir, best_id);
  const float sc = 0.75f + 0.25f * expand;
  const float sz = 72.0f * sc;
  // SongBoard.prefab: closed centre (-425,-27), open moves up 87 px in Unity Y-up (-87 top-down).
  dtex_r(path, cx - 425.0f - sz * 0.5f, y - 27.0f - 87.0f * expand - sz * 0.5f, sz, sz);
}

static void draw_result_clouds(float frame, int clear) {
  static const struct {
    int cloud;
    float y, scale;
    int mirror;
    float x0, a0;
    int nkeys;
    float keys[6][3];
  } layers[11] = {
      {0, 162.60f, 1.0f, 0, 1705.70f, 0, 5, {{0, 1705.7f, 0}, {39, 1701.2f, 1}, {506, 1648.2f, 1}, {586, 1648.2f, 0}, {719, 1648.2f, 0}}},
      {1, 905.25f, 1.0f, 0, 1240.00f, 0, 4, {{0, 1240, 0}, {60, 1214.6f, 1}, {660, 960.45f, 1}, {719, 935.45f, 0}}},
      {1, 934.00f, 1.2f, 1, 1106.30f, 0, 6, {{0, 1106.3f, 0}, {60, 1077.2f, 1}, {585, 786.35f, 1}, {590, 783.85f, 0.914f}, {644, 757.75f, 0}, {719, 757.75f, 0}}},
      {2, 622.00f, 1.0f, 0, 1382.90f, 1, 6, {{0, 1382.9f, 1}, {561, 1224.6f, 1}, {601, 1210.8f, 0}, {669, 1210.8f, 0}, {670, 1415.2f, 0}, {719, 1382.9f, 1}}},
      {3, 873.25f, 1.0f, 0, -272.10f, 1, 6, {{0, -272.1f, 1}, {507, -530.15f, 1}, {601, -543.95f, 0}, {643, -543.95f, 0}, {644, -235.3f, 0}, {719, -272.1f, 1}}},
      {4, 873.25f, 1.0f, 0, 668.65f, 0, 4, {{0, 668.65f, 0}, {68, 616, 1}, {660, 158.15f, 1}, {719, 112.45f, 0}}},
      {5, 595.25f, 1.0f, 0, 468.00f, 0, 5, {{0, 468, 0}, {91, 437.85f, 1}, {624, 214.25f, 1}, {704, 200.45f, 0}, {719, 200.45f, 0}}},
      {6, -17.70f, 1.0f, 0, 1645.00f, 1, 6, {{0, 1645, 1}, {421, 1589.8f, 1}, {480, 1571.4f, 0}, {565, 1571.4f, 0}, {566, 1663.4f, 0}, {719, 1645, 1}}},
      {2, 75.10f, 0.6f, 1, 346.40f, 0, 4, {{0, 346.4f, 0}, {50, 328, 1}, {660, 19, 1}, {719, -10.2f, 0}}},
      {6, 214.30f, 1.0f, 0, 767.80f, 1, 6, {{0, 767.8f, 1}, {551, 505.2f, 1}, {610, 482.2f, 0}, {679, 482.2f, 0}, {680, 786.2f, 0}, {719, 767.8f, 1}}},
      {7, 400.75f, 1.0f, 0, -190.35f, 0, 4, {{0, -190.35f, 0}, {60, -201.4f, 1}, {660, -454.6f, 1}, {719, -468.4f, 0}}},
  };
  char path[64];
  for (int i = 0; i < 11; ++i) {
    float tx = layers[i].x0, a = layers[i].a0;
    for (int k = 0; k + 1 < layers[i].nkeys; ++k) {
      if (frame >= layers[i].keys[k][0] && frame <= layers[i].keys[k + 1][0]) {
        const float f0 = layers[i].keys[k][0], f1 = layers[i].keys[k + 1][0];
        const float t = (f1 > f0) ? (frame - f0) / (f1 - f0) : 0.0f;
        tx = layers[i].keys[k][1] + (layers[i].keys[k + 1][1] - layers[i].keys[k][1]) * t;
        a = layers[i].keys[k][2] + (layers[i].keys[k + 1][2] - layers[i].keys[k][2]) * t;
        break;
      }
    }
    if (a <= 0.004f) continue;
    snprintf(path, sizeof path, "result/background/%s%d.png",
             clear ? "bg_cloud_clear_" : "bg_cloud_", layers[i].cloud);
    GfxTexture* t = skin_get(path);
    if (!t) continue;
    // Cloud textures are stored at 0.5x of design resolution.
    const float dw = (float)gfx_texture_width(t) * 2.0f * layers[i].scale;
    const float dh = (float)gfx_texture_height(t) * 2.0f * layers[i].scale;
    const float dx = layers[i].mirror ? (tx - dw) : tx;
    sel_flip(path, dx, layers[i].y, dw, dh, layers[i].mirror,
             OTPV_RGBA(255, 255, 255, (uint32_t)(a * 255.0f)));
  }
}

// Song libraries may omit any course. Edit and Oni share the fourth slot.
static const OtpvCourseInfo* slot_course(const OtpvSongEntry* s, int selected, int slot) {
  const OtpvCourseInfo* match = NULL;
  for (int j = 0; j < s->num_courses; ++j) {
    const OtpvCourseInfo* c = &s->courses[j];
    if (c->course_id != slot && !(slot == 3 && c->course_id == 4)) continue;
    if (j == selected) return c;
    if (!match || c->course_id == slot) match = c;
  }
  return match;
}

// SongBoard.prefab and CourseSelect.Enso use different origins and sprites.
static void course_badge(const OtpvCourseInfo* c, int slot, int card, float x) {
  int id = c ? c->course_id : slot;
  if (id < 0 || id > 4 || (!card && !c)) return;
  char path[112];
  const char* names[] = {"简单", "普通", "困难", "魔王", "里魔王"};
  int lv = c ? (int)fmax(1,fmin(11,round(c->level))) : 0;
  if (!card) {
    snprintf(path,sizeof path,"song_select/yellow_box/frame_score/%d.png",id);
    dtex_r(path,x-92,567,184,96);
    snprintf(path,sizeof path,"song_select/yellow_box/star/%d.png",id);
    dtex_r(path,x+7,595,40,40);
    snprintf(path,sizeof path,"song_select/yellow_box/level_number/%d.png",id*11+lv-1);
    dtex_r(path,x+37,591,48,48);
    if (c && c->has_branch)
      dtex_r("song_select/yellow_box/branch_indicator.png", x - 89.0f, 572.0f, 40.0f, 40.0f);
    sel_text_fit(x-42,645,18,84,WHITE,1,GFX_FONT_TITLE,names[id]);
    return;
  }
  snprintf(path,sizeof path,"song_select/diff_select/difficulty_bar/%d.png",id);
  sel_tex(path,x-100,403,200,360,c ? WHITE : OTPV_RGBA(255,255,255,102));
  if (!c) return;
  sel_text_fit(x,632,34,174,WHITE,1,GFX_FONT_TITLE,names[id]);
  int crown = c->best_crown;
  if (crown < 0 || crown > 3) crown = 0;
  sel_uv(SEL "diff_crown.png",crown*.25f,0,(crown+1)*.25f,1,x-78,425,40,40,WHITE);
  sel_uv(SEL "diff_star.png",0,0,1.f/12,1,x-40,649,56,40,WHITE);
  sel_uv(SEL "diff_star.png",lv/12.f,0,(lv+1)/12.f,1,x-4,651,56,40,WHITE);
  sel_tex(id == 4 ? "song_select/diff_select/ura_oni_plate.png" : SEL "level_bar.png",
          x-86,687,172,24,WHITE);
  for (int j=0; j<lv && j<10; ++j) dtex_r(SEL "dot.png",x-79+j*15,687,24,24);
  if (c->has_branch)
    dtex_r("song_select/yellow_box/branch_indicator_diff.png", x - 20.0f, 707.0f, 40.0f, 40.0f);
}

static void course_row(const OtpvSongEntry* s, int selected, int card) {
  const OtpvCourseInfo* columns[4];
  int count=0;
  for (int i=0;i<4;++i) {
    columns[i]=slot_course(s,selected,i);
    if (columns[i]) ++count;
  }
  int index=0;
  for (int i=0;i<4;++i) {
    if (!card && !columns[i]) continue;
    // PlatePosition: shared Oni/Ura column; missing courses take no space.
    float x=card ? 745+i*215 : 960+(index-(count-1)*.5f)*182;
    course_badge(columns[i],i,card,x);
    ++index;
  }
}

static float option_slide_in_ms(float ms) {
  // OptionMenu.SlideIn: 548 px in 333.33 ms through a 75 px overshoot.
  const float dur = 333.33f, peak_ms = dur * 0.7368f, peak = 548.0f + 75.0f;
  if (ms <= 0.0f) return 0.0f;
  if (ms < peak_ms) return peak * ms / peak_ms;
  if (ms < dur) return peak + (548.0f - peak) * (ms - peak_ms) / (dur - peak_ms);
  return 548.0f;
}

static void option_text_left(float x, float cy, float size, uint32_t col, const char* s) {
  gfx_set_font(GFX_FONT_UI);
  const float sc = size / 36.0f;
  const float sx = DSX(x), sy = DSY(cy) - size * 0.25f;
  for (int i = 0; i < 8; ++i) {
    const float a = i * 0.78539816f;
    gfx_text(sx + 2.0f * cosf(a), sy + 2.0f * sinf(a), OTPV_RGB(0, 0, 0), sc, s);
  }
  gfx_text(sx, sy, col, sc, s);
  gfx_set_font(GFX_FONT_UI);
}

static const char* option_badge_path(const OtpvGame* g, int row) {
  // PlayOptions.Badges / OptionPanel.Icon: only modified options carry a badge.
  if (row == 0) return g->auto_play ? "song_select/modifier/mod_auto.png" : NULL;
  if (row == 1 && g->opt_speed > 10) {
    switch (g->opt_speed) {
      case 11: return "song_select/modifier/mod_speed_x1_1.png";
      case 12: return "song_select/modifier/mod_speed_x1_2.png";
      case 13: return "song_select/modifier/mod_speed_x1_3.png";
      case 14: return "song_select/modifier/mod_speed_x1_4.png";
      case 15: return "song_select/modifier/mod_speed_x1_5.png";
      case 16: return "song_select/modifier/mod_speed_x1_6.png";
      case 17: return "song_select/modifier/mod_speed_x1_7.png";
      case 18: return "song_select/modifier/mod_speed_x1_8.png";
      case 19: return "song_select/modifier/mod_speed_x1_9.png";
      case 20: return "song_select/modifier/mod_speed_x2.png";
      case 25: return "song_select/modifier/mod_speed_x2_5.png";
      case 30: return "song_select/modifier/mod_speed_x3.png";
      case 35: return "song_select/modifier/mod_speed_x3_5.png";
      case 40: return "song_select/modifier/mod_speed_x4.png";
      default: break;
    }
  }
  if (row == 2) return g->opt_display ? "song_select/modifier/mod_doron.png" : NULL;
  if (row == 3) return g->opt_inverse ? "song_select/modifier/mod_abekobe.png" : NULL;
  if (row == 4) {
    if (g->opt_random == 2) return "song_select/modifier/mod_detarame.png";
    if (g->opt_random == 1) return "song_select/modifier/mod_kimagure.png";
  }
  return NULL;
}

static void draw_option_panel(const OtpvGame* g) {
  // PlayOptions.prefab: root 1920x1080; Board (0,-532); Top at (215,-269) 420x538,
  // so at rest the panel spans design x=5..425, y=532..1070 (left edge of the screen).
  const float slide = option_slide_in_ms(g->option_timer * 1000.0f);
  const float py = 1080.0f - slide;
  gfx_rect(0.0f, 0.0f, 960.0f, 544.0f, OTPV_RGBA(0, 0, 0, 120));
  dtex_r("song_select/modifier/top.png", 5.0f, py, 420.0f, 538.0f);
  dtex_r("song_select/modifier/1p.png", 32.0f, py + 17.0f, 64.0f, 64.0f);
  sel_text_fit(215.0f, py + 49.0f, 32.0f, 330.0f, WHITE, 1, GFX_FONT_TITLE,
               "演奏选项");
  static const char* const names[7] = {"自动", "速度", "隐身", "反转",
                                       "随机", "跳过演奏", "音色"};
  static const float row_y[7] = {114.0f, 175.0f, 236.0f, 297.0f, 358.0f, 419.0f, 480.0f};
  char val[32];
  // option_cursor.txt: 60-frame pulse 1.0 -> 0.1992 -> 1.0.
  const float opt_f = fmodf(g->time_sec * 60.0f, 59.0f);
  const float opt_pulse = opt_f < 29.0f ? (1.0f - (1.0f - 0.1992f) * (opt_f / 29.0f))
                                        : (0.1992f + (1.0f - 0.1992f) * ((opt_f - 29.0f) / 30.0f));
  const float nt = g->opt_nudge_timer > 0.0f ? (1.0f - g->opt_nudge_timer / 0.25f) : 1.0f;
  const float nudge = g->opt_nudge_timer > 0.0f ? 5.0f * (1.0f - nt * (2.0f - nt)) : 0.0f;
  for (int row = 0; row < 7; ++row) {
    const float cy = py + row_y[row];
    const uint32_t col = (row == 5) ? OTPV_RGBA(255, 255, 255, 160) : WHITE;
    sel_tex("song_select/modifier/mod_bg.png", 31.0f, cy - 28.0f, 368.0f, 56.0f, WHITE);
    if (row == g->option_row) {
      sel_tex("song_select/modifier/mod_bg_highlight.png", 31.0f, cy - 28.0f, 368.0f, 56.0f,
              OTPV_RGBA(255, 255, 255, (uint32_t)(opt_pulse * 255.0f)));
    }
    if (row == 5)  // OptionMenu.IsGreyed: 演奏スキップ
      gfx_rect(DSX(31.0f), DSY(cy - 28.0f), DSW(368.0f), DSH(56.0f), OTPV_RGBA(0, 0, 0, 56));
    const char* badge = option_badge_path(g, row);
    if (badge) dtex_r(badge, 165.0f, cy - 20.0f, 40.0f, 40.0f);
    option_text_left(44.0f, cy, 26.0f, col, names[row]);
    // Draw mod_box first (yellow tint when off-default), then arrows on current row (OptionPanel.cs).
    const int changed = (row == 0 && g->auto_play) || (row == 1 && g->opt_speed > 10) ||
                        (row == 2 && g->opt_display) || (row == 3 && g->opt_inverse) ||
                        (row == 4 && g->opt_random) || (row == 6 && g->opt_mute);
    sel_tex("song_select/modifier/mod_box.png", 208.0f, cy - 20.0f, 184.0f, 40.0f,
            changed ? OTPV_RGB(255, 255, 110) : WHITE);
    if (row == g->option_row) {
      const float la_dx = g->opt_nudge_dir < 0 ? -nudge : 0.0f;
      const float ra_dx = g->opt_nudge_dir > 0 ? nudge : 0.0f;
      dtex_r("song_select/modifier/blue_arrow.png", 204.0f + la_dx, cy - 16.0f, 32.0f, 32.0f);
      sel_flip("song_select/modifier/blue_arrow.png", 364.0f + ra_dx, cy - 16.0f, 32.0f, 32.0f, 1, WHITE);
    }
    val[0] = '\0';
    switch (row) {
      case 0: snprintf(val, sizeof val, "%s", g->auto_play ? "开" : "关"); break;
      case 1: snprintf(val, sizeof val, "%.1f", (g->opt_speed > 0 ? g->opt_speed : 10) / 10.0); break;
      case 2: snprintf(val, sizeof val, "%s", g->opt_display ? "开" : "关"); break;
      case 3: snprintf(val, sizeof val, "%s", g->opt_inverse ? "开" : "关"); break;
      case 4:
        snprintf(val, sizeof val, "%s",
                 g->opt_random == 2 ? "乱来" : g->opt_random == 1 ? "随性" : "关");
        break;
      case 5: snprintf(val, sizeof val, "关"); break;
      case 6: snprintf(val, sizeof val, "%s", g->opt_mute ? "静音" : "太鼓"); break;
    }
    sel_text_fit(300.0f, cy, 26.0f, 170.0f, col, 1, GFX_FONT_UI, val);
  }
}

static void draw_select_background(const OtpvGame* g) {
  // SongSelectScene.DrawBackground: 2880x1080 strip, 1920 design px / 15 s; 200 ms genre crossfade.
  const float offset = floorf(fmodf(g->time_sec, 7.5f) * 64.f);
  char bp[64];
  const float fade = g->bg_fade_t >= 1.0f ? 1.0f : fmaxf(0.0f, g->bg_fade_t);
  if (fade < 1.0f && g->prev_bg_genre != g->bg_genre) {
    snprintf(bp, sizeof bp, "song_select/box/background/%d.png", g->prev_bg_genre);
    GfxTexture* prev = skin_get(bp);
    if (prev) {
      float unit = gfx_texture_height(prev) / 540.f;
      gfx_texture_draw_uv(prev, offset * unit, 0, 960 * unit, 540 * unit, 0, 2, 960, 540, WHITE);
    }
  }
  snprintf(bp, sizeof bp, "song_select/box/background/%d.png", g->bg_genre);
  GfxTexture* strip = skin_get(bp);
  if (strip) {
    float unit = gfx_texture_height(strip) / 540.f;
    gfx_texture_draw_uv(strip, offset * unit, 0, 960 * unit, 540 * unit, 0, 2, 960, 540,
                        OTPV_RGBA(255, 255, 255, (uint32_t)(fade * 255.0f)));
  }
}

static void draw_folder_wheel(const OtpvGame* g) {
  // SongSelectScene.Boards.cs + anim/folder_board (common_song_select_main_genre_board #73):
  // the selected folder board opens by scaling sy 0.2168 -> 1 over frames select_on(5)..on(20)
  // while its characters slide in (instance_character_l tx/a), the title rides up (title ty
  // 0 -> -94) and the intro line fades in (intro a); the cursor glow pops with cursor_center.
  const int total = g->genre_count + 2;
  const int random_row = total - 2, back_row = total - 1;
  const float closed_sy = lumen_sample(&otpv_fb_board_sy, 1.0f, 0.2168f);
  int front = -(int)roundf(g->wheel_offset);
  for (int k = -6; k <= 7; ++k) {
    if (k == front) continue;
    int r = (k == 7) ? front : k;
    int idx = (g->folder_sel + r + 6 * total) % total;
    float d = r + g->wheel_offset;
    float y = 540.0f + 135.0f * d + 120.0f * fmaxf(-1.0f, fminf(1.0f, d));
    if (y < -90.0f || y > 1170.0f) continue;
    const int sel = (idx == g->folder_sel);
    float f = closed_sy == 0.2168f ? 1.0f
              : sel ? fminf(OTPV_FB_ON, OTPV_FB_SELECT_ON + (g->time_sec - g->folder_sel_at) * 60.0f)
                    : 1.0f;
    const float sy = sel ? lumen_sample(&otpv_fb_board_sy, f, closed_sy) : closed_sy;
    const float un = fmaxf(0.0f, (sy - closed_sy) / (1.0f - closed_sy));  // 0 closed .. 1 open
    float h = 352.0f * sy;
    float cx = 960.0f + fmaxf(-160.0f, fminf(160.0f, d * 40.0f));
    if (sel) {
      static const float glow_keys[10][2] = {
          {0, 1.0f}, {8, 0.9258f}, {15, 0.7344f}, {22, 0.4258f}, {29, 0.0f},
          {32, 0.1914f}, {38, 0.5117f}, {44, 0.75f}, {51, 0.9297f}, {59, 1.0f}};
      const float breathe = anim_curve(glow_keys, 10, fmodf(g->time_sec * 60.0f, 59.0f));
      const float csa = lumen_sample(&otpv_fb_cursor_a, f, 0.0f);
      const float css = lumen_sample(&otpv_fb_cursor_sy, f, 0.2167f);
      if (csa > 0.004f) {
        gfx_set_blend(GFX_BLEND_ADD);
        sel_tex(SEL "glow.png", cx - 512.0f * css, y - (h / 2 + 24.0f) * css,
                1024.0f * css, (h + 48.0f) * css,
                OTPV_RGBA(255, 255, 255, (uint32_t)(csa * breathe * 210.0f)));
        gfx_set_blend(GFX_BLEND_ALPHA);
      }
    }
    char path[96];
    if (idx == back_row) {
      sel_vslice("song_select/box/bar_genre_back.png", cx - 480.0f, y - h / 2, 960.0f, h, 56.0f, 352.0f);
    } else if (idx == random_row) {
      sel_vslice("song_select/box/bar_random.png", cx - 480.0f, y - h / 2, 960.0f, h, 56.0f, 352.0f);
    } else {
      const int skin = folder_skin_of(g, idx);
      if (un > 0.4f) {
        snprintf(path, sizeof path, "song_select/box/folder_graphic/%d.png", skin);
        sel_vslice(path, cx - 480.0f, y - h / 2, 960.0f, h, 56.0f, 352.0f);
      } else {
        snprintf(path, sizeof path, "song_select/box/bar_genre/%d.png", skin);
        sel_vslice(path, cx - 480.0f, y - h / 2, 960.0f, h, 56.0f, 352.0f);
      }
      // Characters slide in from the sides with the open clip (instance_character_l tx/a).
      const float ctx = sel ? lumen_sample(&otpv_fb_chara_tx, f, -340.0f) : -340.0f;
      const float ca = sel ? lumen_sample(&otpv_fb_chara_a, f, 0.0f) : 0.0f;
      if (ca > 0.004f) {
        const int ch_idx = skin <= 9 ? skin : 1;
        snprintf(path, sizeof path, "song_select/box/box_chara/%d.png", ch_idx);
        GfxTexture* ch = skin_get(path);
        if (ch) {
          const float half_w = (float)gfx_texture_width(ch) * 0.5f;
          const float ch_h = 480.0f;
          const uint32_t tint = OTPV_RGBA(255, 255, 255, (uint32_t)(ca * 255.0f));
          gfx_texture_draw_uv(ch, 0.0f, 0.0f, half_w, ch_h, DSX(cx + ctx - half_w * 0.5f),
                              DSY(y - ch_h * 0.5f), DSW(half_w), DSH(ch_h), tint);
          gfx_texture_draw_uv(ch, half_w, 0.0f, half_w, ch_h, DSX(cx - ctx - half_w * 0.5f),
                              DSY(y - ch_h * 0.5f), DSW(half_w), DSH(ch_h), tint);
        }
      }
    }
    char name[64];
    if (idx == random_row) snprintf(name, sizeof name, "随机选曲");
    else if (idx == back_row) snprintf(name, sizeof name, "返回");
    else snprintf(name, sizeof name, "%s", g->genre_names[idx]);
    const float tty = sel ? lumen_sample(&otpv_fb_title_ty, f, 0.0f) : 0.0f;
    sel_text_fit(cx, y + tty - (un > 0.5f ? 32.0f : 0.0f), 46.0f + 10.0f * un, 520.0f, WHITE, 1,
                 GFX_FONT_TITLE, name);
    const float ia = sel ? lumen_sample(&otpv_fb_intro_a, f, 0.0f) : 0.0f;
    if (ia > 0.004f) {
      char sub[64];
      if (idx == random_row) snprintf(sub, sizeof sub, "从 %d 首曲目中随机抽取", g->song_count);
      else if (idx == back_row) snprintf(sub, sizeof sub, "回到全部歌曲列表");
      else snprintf(sub, sizeof sub, "共 %d 首曲目", genre_song_count(g, idx));
      sel_text_fit(cx, y + 40.0f + tty, 30.0f, 520.0f,
                   OTPV_RGBA(255, 255, 255, (uint32_t)(ia * 255.0f)), 1, GFX_FONT_UI, sub);
    }
    // The count balloon hangs under its own folder row (board.Balloon), fading with the intro.
    if (idx < g->genre_count && sel && !g->wheel_offset && ia > 0.004f) {
      const float by = y + h * 0.5f + 6.0f;
      const uint32_t bt = OTPV_RGBA(255, 255, 255, (uint32_t)(ia * 255.0f));
      GfxTexture* bl = skin_get("song_select/box/song_count_balloon.png");
      if (bl) gfx_texture_draw_uv(bl, 0, 0, (float)gfx_texture_width(bl),
                                  (float)gfx_texture_height(bl), DSX(960.0f - 432.0f), DSY(by),
                                  DSW(864.0f), DSH(144.0f), bt);
      char sub[64];
      snprintf(sub, sizeof sub, "%d 首歌曲", genre_song_count(g, idx));
      sel_text_fit(960.0f, by + 54.0f, 36.0f, 760.0f, bt, 1, GFX_FONT_UI, sub);
    }
  }
}

static void render_select(const OtpvGame* g) {
  if (!g->song_count) return;
  const OtpvSongEntry* s = &g->songs[g->sel_song];
  if (!s->num_courses) return;
  const OtpvCourseInfo* c = &s->courses[g->sel_course];
  int id = c->course_id;
  if (id < 0 || id > 4) return;
  char path[80];
  draw_select_background(g);
  int card = g->select_phase == 2;
  if (!card) drum_hint(0);
  else {
    snprintf(path,sizeof path,"song_select/diff_select/diff_tower_shadow/%d.png",id);
    dtex_r(path,-140,68,680,680);
  }
  player_tag(57,919);
  don3d_draw();
  if (card) {
    dtex_r("song_select/diff_select/difficulty_back/0.png",324,48,1272,784);
    // Source sprites: diff_select/back_ja.png, option_ja.png, 1p_balloon.png.
    sel_tex("song_select/diff_select/back_ja.png",376,398,128,128,WHITE);
    sel_tex("song_select/diff_select/option_ja.png",508,398,128,128,WHITE);
    draw_course_guide(g->time_sec);
    const int focus = (g->diff_focus >= -2 && g->diff_focus <= 3) ? g->diff_focus : course_slot(g);
    float x = 745 + ((focus >= 0 ? focus : 0) + g->cursor_offset) * 215;
    if (focus == -2) x = 440;
    else if (focus == -1) x = 572;
    sel_text_fit(960,178,54,1090,WHITE,1,GFX_FONT_TITLE,s->title);
    sel_text_fit(960,242,36,1090,WHITE,1,GFX_FONT_UI,visible_subtitle(s->subtitle));
    if (focus >= 0) {
      sel_tex(SEL "cursor.png",x-124,379,248,408,WHITE);
    } else {
      // CourseSelect.Enso scene: ButtonCursor (440,-462) 168x168, sprite yellow_box/s_crown_clear.png;
      // SongSelectScene.Drawing moves it from Back (440) to Option (572) with the cursor. Plain
      // Image alpha -- no pulse.
      dtex_r("song_select/yellow_box/s_crown_clear.png", x - 84.0f, 462.0f - 84.0f, 168.0f, 168.0f);
    }
    // Selector 1P balloon follows the cursor, including Back and Modifier.
    sel_tex("song_select/diff_select/1p_balloon.png", x-62, 308, 124,124, WHITE);
    if (song_has_course_id(s, 3) && song_has_course_id(s, 4) && !g->option_open) {
      const int show_ura = (c->course_id == 4);
      const float ux = 1390.0f, uy = 800.0f, uw = 188.0f, uh = 46.0f;
      gfx_round_rect(DSX(ux - uw * 0.5f), DSY(uy - uh * 0.5f + 4.0f), DSW(uw), DSH(uh),
                     DSH(uh * 0.5f), OTPV_RGBA(0, 0, 0, 89));
      gfx_round_rect(DSX(ux - uw * 0.5f), DSY(uy - uh * 0.5f), DSW(uw), DSH(uh),
                     DSH(uh * 0.5f), OTPV_RGB(0x1e, 0x16, 0x1a));
      gfx_round_rect(DSX(ux - uw * 0.5f + 4.0f), DSY(uy - uh * 0.5f + 4.0f), DSW(uw - 8.0f),
                     DSH(uh - 8.0f), DSH(uh * 0.5f - 4.0f),
                     show_ura ? OTPV_RGB(0xe4, 0x2c, 0x8f) : OTPV_RGB(0x6c, 0x4a, 0xdc));
      sel_text_fit(ux, uy + 1.0f, 24.0f, uw - 28.0f, WHITE, 1, GFX_FONT_UI,
                   show_ura ? "切换: 魔王" : "切换: 里魔王");
    }
  } else if (g->select_view == 1) {
    draw_folder_wheel(g);
  } else {
    // Paint the most expanded board last so neighbours cannot clip its glow.
    int front = -(int)roundf(g->wheel_offset);
    for (int k=-6; k<=7; ++k) {
      if (k == front) continue;
      int r = k == 7 ? front : k;
      if (r && g->song_count == 1) continue;
      int idx = (g->sel_song+r+6*g->song_count)%g->song_count;
      const OtpvSongEntry* it = &g->songs[idx];
      float d = r + g->wheel_offset;
      float expand = fmaxf(0,1-fabsf(d));
      float y = 540 + 135*d + 120*fmaxf(-1,fminf(1,d));
      if (y < -90 || y > 1170) continue;
      float h = 164 + 188*expand;
      if (expand > .5f) {
        // Exact cursor_glow.txt 60-frame pulse (0..59 @ 60 fps), additive blend.
        static const float glow_keys[10][2] = {
            {0, 1.0f}, {8, 0.9258f}, {15, 0.7344f}, {22, 0.4258f}, {29, 0.0f},
            {32, 0.1914f}, {38, 0.5117f}, {44, 0.75f}, {51, 0.9297f}, {59, 1.0f}};
        const float a = anim_curve(glow_keys, 10, fmodf(g->time_sec * 60.0f, 59.0f));
        gfx_set_blend(GFX_BLEND_ADD);
        sel_tex(SEL "glow.png", 448, y - h / 2 - 24, 1024, h + 48,
                OTPV_RGBA(255, 255, 255, (uint32_t)(a * 210.0f)));
        gfx_set_blend(GFX_BLEND_ALPHA);
      }
      float cx = 960 + fmaxf(-160,fminf(160,d*40));
      snprintf(path, sizeof path, "song_select/box/bar_genre/%d.png",
               g->genre_filter >= 0 ? folder_skin_of(g, song_folder_of(g, idx)) : 0);
      sel_vslice(path,cx-480,y-h/2,960,h,56,352);
      draw_song_board_crown(it,cx,y,expand);
      sel_text_fit(cx,y-66*expand,44+6*expand,780,WHITE,1,GFX_FONT_TITLE,it->title);
      if (expand > .65f) sel_text_fit(cx,y-24,30,780,WHITE,1,GFX_FONT_UI,visible_subtitle(it->subtitle));
    }
  }
  if (!g->wheel_offset && g->select_view == 0) {
    if (!card && s->maker[0]) {
      // BoardBalloons.cs: Tip=123, Dip=8, BodyCentre=72 on open board frame top (540-176+18=382).
      char credit[160];
      snprintf(credit,sizeof credit,"谱师：%s",s->maker);
      dtex_r("song_select/box/song_count_balloon.png",528,251,864,144);
      sel_text_fit(960,323,36,760,WHITE,1,GFX_FONT_UI,credit);
    }
    GfxTexture* cover = skin_jacket(s->jacket[0] ? s->jacket : s->tja_path);
    if (cover) {
      // SongJacketView.cs: centre (1740,430), max side 288 keeping aspect, 8 px white + 6 px black edge.
      const float cw = (float)gfx_texture_width(cover), ch = (float)gfx_texture_height(cover);
      const float longest = fmaxf(1.0f, fmaxf(cw, ch));
      const float jw = cw * (288.0f / longest), jh = ch * (288.0f / longest);
      gfx_round_rect(DSX(1740.0f - jw * 0.5f - 14.0f), DSY(430.0f - jh * 0.5f - 14.0f),
                     DSW(jw + 28.0f), DSH(jh + 28.0f), DSW(18.0f), OTPV_RGB(0, 0, 0));
      gfx_round_rect(DSX(1740.0f - jw * 0.5f - 8.0f), DSY(430.0f - jh * 0.5f - 8.0f),
                     DSW(jw + 16.0f), DSH(jh + 16.0f), DSW(12.0f), WHITE);
      gfx_texture_draw(cover,DSX(1740.0f - jw * 0.5f),DSY(430.0f - jh * 0.5f),DSW(jw),DSH(jh),WHITE);
    }
  }
  if ((card || fabsf(g->wheel_offset) < .045f) && g->select_view == 0)
    course_row(s,g->sel_course,card);
  draw_score_table(g, id);
  if (!card) {
    // Compact L/R folder-view mode pill in top-right (above jacket zone).
    gfx_round_rect(DSX(1584.0f), DSY(24.0f), DSW(312.0f), DSH(50.0f), DSH(25.0f),
                   OTPV_RGBA(24, 18, 26, 200));
    gfx_round_rect(DSX(1588.0f), DSY(28.0f), DSW(304.0f), DSH(42.0f), DSH(21.0f), WHITE);
    sel_text_fit(1740.0f, 49.0f, 24.0f, 280.0f, OTPV_RGB(40, 30, 24), 0, GFX_FONT_UI,
                 g->select_view == 1 ? "L / R · 全部歌曲" : "L / R · 流派文件夹");
  }
  if (c->best_score>0) {
    // Positioned cleanly between ScoreTable (bottom 503) and Don-chan (top 685).
    sel_nineslice(SEL "score_panel.png",24,530,310,138,24,64,64);
    sel_text_c(179,566,30,WHITE,1,GFX_FONT_UI,"个人最佳");
    snprintf(path,sizeof path,"%d",c->best_score);
    sel_text_c(179,624,42,WHITE,1,GFX_FONT_UI,path);
  }
  if (g->auto_play) {
    if (card) sel_tex(SEL "mod_auto.png",596,486,40,40,WHITE);
    else sel_tex(SEL "mod_auto.png",270,933,40,40,WHITE);
  }
  if (card && g->option_open) draw_option_panel(g);
}

// ---------------------------------------------------------------- Play
static void draw_soul_gauge(const OtpvGame* g, float lane_top) {
  const int clear_cell = clear_cells(g);
  const float shift = (float)(clear_cell - 30) * 21.0f;

  GfxTexture* empty = skin_get("game/gauge/1p_unfilled.png");
  const float pieces[][3] = {
      {0.0f, 18.0f, 18.0f}, {20.0f, 24.0f, 597.0f + shift}, {26.0f, 55.0f, 29.0f},
      {57.0f, 61.0f, 418.0f - shift}, {63.0f, 65.0f, 2.0f}, {67.0f, 71.0f, 136.0f}};
  if (empty) {
    float x = 720.0f;
    const float eh = (float)gfx_texture_height(empty);
    for (int i = 0; i < 6; ++i) {
      const float from = pieces[i][0], to = pieces[i][1], w = pieces[i][2];
      gfx_texture_draw_uv(empty, from, 0.0f, to - from, eh, DSX(x), DSY(lane_top - 72.0f),
                          DSW(w), DSH(eh), WHITE);
      x += w;
    }
  }

  // SoulGaugeView.ShowTime: FilledCells = floor(points*50/10000); a cell counted since
  // previousPoints is still fading in over CellFade.anim's 450 ms, so it is hidden from the
  // solid runs and the fade sprite (one bar's width, the clear cell's capFade or the gold
  // cells' goldFade) is drawn over it instead.
  const int filled = (int)(g->gauge / 200.0);  // 0..50 cells of 2%
  const int length = filled > 50 ? 50 : filled;
  const double cell_elapsed = (g->song_ms - g->gauge_cell_changed_ms) * 0.001;
  const int prev_filled = (int)(g->gauge_prev_points / 200.0);
  const int pending = length > prev_filled && cell_elapsed >= 0.0 && cell_elapsed < 0.45;
  const int solid = pending ? length - 1 : length;
  for (int cell = 0; cell < solid && cell < clear_cell - 1; ++cell) {
    dtex_r("game/gauge/1p_bar.png", 738.0f + (float)cell * 21.0f, lane_top - 27.0f, 21.0f, 33.0f);
  }
  if (g->gauge >= clear_cell * 200 && !(pending && length == clear_cell)) {
    dtex_r("game/gauge/bar_clear_transition.png", 738.0f + (float)(clear_cell - 1) * 21.0f,
           lane_top - 63.0f, 24.0f, 72.0f);
  }
  for (int cell = clear_cell; cell < solid; ++cell) {
    const float cx = 738.0f + (float)cell * 21.0f;
    dtex_r("game/gauge/bar_clear_top.png", cx, lane_top - 60.0f, 21.0f, 34.0f);
    dtex_r("game/gauge/bar_clear_bottom.png", cx, lane_top - 26.0f, 21.0f, 32.0f);
  }
  if (pending) {
    const char* fs = length == clear_cell ? "game/gauge/bar_clear_transition_fade.png"
                   : length > clear_cell ? "game/gauge/bar_clear_fade.png"
                                         : "game/gauge/1p_bar_fade.png";
    GfxTexture* ft = skin_get(fs);
    if (ft) {
      const float fa = (float)(cell_elapsed / 0.45);
      sel_tex(fs, 738.0f + (float)(length - 1) * 21.0f,
              lane_top - (length >= clear_cell ? 60.0f : 27.0f),
              (float)gfx_texture_width(ft), (float)gfx_texture_height(ft),
              OTPV_RGBA(255, 255, 255, (uint32_t)(fa * 255.0f)));
    }
  }

  // SoulRainbow<Easy|Normal|Hard>.anim (SoulGaugeView.ShowRainbow): the clip is a 0.6 s intro
  // (RainbowA fades in linearly over 0.45 s, RainbowB ramps up with its window) and then a
  // 0.6 s loop of the eight 75 ms rainbow frames. RainbowA shows the current frame; RainbowB
  // one frame ahead, ramping linearly from 0 to 1 every 75 ms in the loop. Time restarts when
  // the gauge becomes full and loops in 0.6..1.2 s after that.
  if (length == 50) {
    const char* rainbow = clear_cell == 30 ? "game/gauge/rainbow_easy.png"
                        : clear_cell == 35 ? "game/gauge/rainbow_normal.png"
                                           : "game/gauge/rainbow_hard.png";
    float rt = g->full_gauge_sec;
    if (rt >= 1.2f) rt = 0.6f + fmodf(rt - 0.6f, 0.6f);
    const int k = (int)(rt / 0.075f);
    const float u = rt / 0.075f - (float)k;
    const int celA = k % 8, celB = (k + 1) % 8;
    const float aA = fminf(1.0f, fmaxf(0.0f, rt / 0.45f));
    float aB;
    if (rt >= 0.45f) aB = u;
    else aB = (u * u + (float)k * u) / 6.0f;  // keys: window k ramps to (k+1)/6
    if (celA < 8) dtex_uv(rainbow, 0.0f, 78.0f * (float)celA, 1057.0f, 78.0f, 731.0f, lane_top - 67.0f,
                          1057.0f, 78.0f, OTPV_RGBA(255, 255, 255, (uint32_t)(aA * 255.0f)));
    if (celB < 8) dtex_uv(rainbow, 0.0f, 78.0f * (float)celB, 1057.0f, 78.0f, 731.0f, lane_top - 67.0f,
                          1057.0f, 78.0f, OTPV_RGBA(255, 255, 255, (uint32_t)(aB * 255.0f)));
  }
  GfxTexture* tick = skin_get("game/gauge/tick.png");
  if (tick) {
    for (int cell = 0; cell <= 50; ++cell) {
      const float cut = (cell >= clear_cell) ? 0.0f : 33.0f;
      gfx_texture_draw_uv(tick, 0.0f, cut, (float)gfx_texture_width(tick),
                          (float)gfx_texture_height(tick) - cut, DSX(732.0f + (float)cell * 21.0f),
                          DSY(lane_top - 60.0f + cut), DSW((float)gfx_texture_width(tick)),
                          DSH((float)gfx_texture_height(tick) - cut), OTPV_RGBA(255, 255, 255, 173));
    }
  }

  const int clear = g->gauge >= clear_cell*200;
  dtex_r(clear ? "game/gauge/clear_ja.png" : "game/gauge/clear_dark_ja.png", 1350.0f + shift,
         lane_top - 74.0f, 200.0f, 70.0f);
  int flame=(int)(fmax(0,g->song_ms)/50)%8;
  if (solid==50) {
    char fire[64];
    snprintf(fire,sizeof fire,"game/gauge/tamashii_fire/%d.png",flame);
    dtex_r(fire,1717,lane_top-233,320,320);
  }
  dtex_r(clear ? "game/gauge/tamashii.png" : "game/gauge/tamashii_dark.png", 1790.0f,
         lane_top - 74.0f, 88.0f, 88.0f);
  if (solid==50 && flame%4<2) {
    gfx_set_blend(GFX_BLEND_ADD);
    // SoulGaugeView.ShowSoul: Alpha(soulOverlay, 0.5f); enabled on frames 0, 1, 4, 5.
    sel_tex("game/gauge/tamashii_overlay.png",1790,lane_top-74,88,88,OTPV_RGBA(255,255,255,128));
    gfx_set_blend(GFX_BLEND_ALPHA);
  }
}

// NoteLaneRenderer.RenderMoji: the text under a note, 123 design px below it. Moji0..11 occupy rows
// 1..12 of the atlas, the Kadon's Moji12 row 0; a drumroll has a strip from its head to its tail and the tail's own text.
static void draw_moji(int moji, float x, float y) {
  if (moji < 0) return;
  dtex_uv("game/notes/moji.png", 0, moji == 12 ? 0 : (moji + 1) * 48, 256, 48, x - 128, y + 123 - 24, 256, 48, WHITE);
}
static void note_caption(const OtpvNote* n, float x, float y, float tail_x, float tail_y) {
  const int drumroll = n->kind == OTPV_NOTE_ROLL || n->kind == OTPV_NOTE_BIG_ROLL;
  const float right = drumroll && tail_x > x ? tail_x : x;
  if (right < 370 || x > 2048) return;
  if (drumroll && tail_x > x)
    dtex_uv("game/notes/moji_drumroll_mid.png", 0, 0, 8, 48, x, y + 123 - 24, tail_x - x + 8, 48, WHITE);
  draw_moji(n->moji, x, y);
  if (drumroll) draw_moji(10, tail_x, tail_y);
}

// NoteArcPath.Position (seat 0, startDx/startDy 0): the thirty-frame cubic flight in
// lane-local design units, Y down, from the judge (618,110) to the soul badge (1834,-30).
static void note_arc_pos(double t, double* ox, double* oy) {
  if (t < 0.0) t = 0.0;
  if (t > 1.0) t = 1.0;
  const double u = 1.0 - t;
  const double a = 3.0 * u * u * t, b = 3.0 * u * t * t;
  *ox = (u*u*u + a) * 618.0 + a * 196.8 + (b + t*t*t) * 1834.0 - b * 300.4;
  *oy = (u*u*u + a) * 110.0 + a * (-474.8) + (b + t*t*t) * (-30.0) + b * (-419.3);
}

static const char* arc_sprite(int kind) {
  static const char* const small[] = {"Note1", "Note2", "Note3", "Note4"};
  return kind == OTPV_NOTE_KADON ? "Note16" : kind >= 1 && kind <= 4 ? small[kind - 1] : NULL;
}

static void draw_flights(const OtpvGame* g) {
  // NoteArcView.ShowTrails: a big note's trail lives 5 + 8*3 + 13 frames (60 fps, ~0.7 s); at
  // frames 5 + 3 j (j = 0..8) it leaves a firework burst at the arc point the note reached at
  // frame 2.58 + 3.085 j, each burst cycling the thirteen 256 px frames of firework.png.
  for (int t_i = 0; t_i < 16; ++t_i) {
    const double start = g->trail_start_ms[t_i];
    if (start <= -1e11) continue;
    const double frame = (g->song_ms - start) * 0.001 / 0.01667;
    if (frame < 0.0 || frame >= 5.0 + 8.0 * 3.0 + 13.0) continue;
    for (int j = 0; j < 9; ++j) {
      const double age = frame - (5.0 + 3.0 * j);
      if (age < 0.0) break;
      if (age >= 13.0) continue;
      double px, py;
      note_arc_pos((2.58 + 3.085 * j) / 30.0, &px, &py);
      const int f = (int)age;
      dtex_uv("game/hit_effect/firework.png", (float)(f % 4) * 256.0f, (float)(f / 4) * 256.0f,
              256.0f, 256.0f, (float)px - 128.0f, 276.0f + (float)py - 128.0f, 256.0f, 256.0f,
              WHITE);
    }
  }
  // NoteArcView.Spawn: the flying note head along NoteArcPath.
  for (int i=0; i<FLY_COUNT(g); ++i) {
    const OtpvFlyNote* f = &g->fly_notes[(g->fly_next+i)%FLY_COUNT(g)];
    const char* sprite = arc_sprite(f->kind);
    if (!f->active || !sprite) continue;
    const double t = fminf(1.0, f->age / ARC_SECONDS);
    double fx, fy;
    note_arc_pos(t, &fx, &fy);
    atlas_sprite(NOTES_ATLAS,sprite,(float)fx-96,(float)(276.0+fy)-96,WHITE);
  }
  const char* landed = arc_sprite(g->landed_kind);
  if (g->landed_timer<=0 || !landed) return;
  float t = .383f-g->landed_timer;
  float size = 185.6f+162.4f*fminf(1,fmaxf(0,(t-.1167f)/.266f));
  int cel = t<.0333f ? 0 : t<.0666f ? 1 : 2;
  uint32_t oa = (unsigned)(255*fminf(1,g->landed_timer/.083f));
  // GaugeHitEffect.anim: the burst's colour is stepped (Infinity tangents) at 0.1167 and
  // 0.1547 s: (0.9922, 0.9765, 0) -> (1, 0.6314, 0.2157) -> (0.902, 0.1608, 0.2157).
  uint32_t burst_tint = (t < 0.1167f) ? OTPV_RGBA(253, 249, 0, oa)
                      : (t < 0.1547f) ? OTPV_RGBA(255, 161, 55, oa)
                                      : OTPV_RGBA(230, 41, 55, oa);
  gfx_set_blend(GFX_BLEND_ADD);
  dtex_uv("game/gauge/hit_effect.png",232*cel,0,232,232,1834-size/2,246-size/2,size,size,burst_tint);
  gfx_set_blend(GFX_BLEND_ALPHA);
  atlas_sprite(NOTES_ATLAS,landed,1738,150,OTPV_RGBA(255,255,255,oa));
}

static float anim_curve(const float (*pts)[2], int count, float t) {
  if (count <= 0) return 0.0f;
  if (t <= pts[0][0]) return pts[0][1];
  for (int i = 1; i < count; ++i) {
    if (t <= pts[i][0]) {
      const float dt = pts[i][0] - pts[i - 1][0];
      const float u = dt > 0.0f ? (t - pts[i - 1][0]) / dt : 0.0f;
      return pts[i - 1][1] + (pts[i][1] - pts[i - 1][1]) * u;
    }
  }
  return pts[count - 1][1];
}

// NoteScroll.Place at one moment of the play: the song's whole millisecond and each route's beat clock.
typedef struct {
  const OtpvLoadedChart* chart;
  double ms, clock16[3];
  double speed;   // the speed option, which multiplies #SCROLL across the lane
} LaneClock;

static LaneClock lane_clock(const OtpvLoadedChart* c, double now_ms, double speed) {
  LaneClock k;
  k.chart = c;
  k.ms = branch_whole_ms(c, now_ms);
  k.speed = speed;
  for (int r = 0; r < 3; ++r) k.clock16[r] = branch_clock16_at(c, r, now_ms);
  return k;
}

// How far from the judge something of a chart stands, cut to whole design pixels. #NMSCROLL goes by
// its own time and BPM; #BMSCROLL and #HBSCROLL by the beat clock of its route, common notes reading
// Normal's. `standing` is how long before its time a #SUDDEN note starts to move, 0 once it does.
static void lane_place(const LaneClock* k, int mode, double scroll_x, double scroll_y, double bpm,
                       int route, double head_ms, double head16, double at_ms, double at16,
                       double standing, float* x, float* y) {
  if (mode == 0) {
    const double ms = at_ms - k->ms, move = standing > 0.0 ? standing + (at_ms - head_ms) : ms;
    *x = (float)trunc(scroll_x * k->speed * move * bpm / 240000.0 * 1440.0);
    *y = (float)trunc(scroll_y * ms * bpm / 240000.0 * 1440.0);
    return;
  }
  const double d16 = at16 - k->clock16[route];
  double move = d16;
  if (standing > 0.0)
    move = branch_clock16_at(k->chart, route, head_ms) - branch_clock16_at(k->chart, route, head_ms - standing) +
           (at16 - head16);
  *x = (float)trunc((mode == 1 ? 1.0 : scroll_x * k->speed) * move / 16.0 * 1440.0);
  *y = (float)trunc((mode == 1 ? 0.0 : scroll_y) * d16 / 16.0 * 1440.0);
}

// Where a note's head and tail are, from the judge.
static void note_place(const LaneClock* k, const OtpvNote* n, float* x, float* y, float* tail_x, float* tail_y) {
  const int route = n->branch < 0 ? 0 : n->route;
  double standing = n->sudden_move < 1e29 ? trunc(n->sudden_move * 1000.0) : 0.0;
  if (k->ms >= n->time_ms - standing) standing = 0.0;
  lane_place(k, n->scroll_mode, n->scroll, n->scroll_y, n->bpm, route, n->time_ms, n->clock16, n->time_ms,
             n->clock16, standing, x, y);
  lane_place(k, n->scroll_mode, n->scroll, n->scroll_y, n->bpm, route, n->time_ms, n->clock16, n->end_ms,
             n->end_clock16, standing, tail_x, tail_y);
}

// NoteLaneRenderer.Render's `alive`: the route shown, #SUDDEN's appearance, and only a hit removes a
// note: a drumroll resolved at its tail and a note missed by timeout scroll on out of the lane.
static int note_alive(const OtpvGame* g, const OtpvNote* n) {
  if (g->opt_display || n->kind == OTPV_NOTE_ADLIB) return 0;  // ドロン hides the notes, not the bars
  const int drumroll = n->kind == OTPV_NOTE_ROLL || n->kind == OTPV_NOTE_BIG_ROLL;
  if (n->state != 0 && !n->missed && !drumroll) return 0;
  // ChartNote.SuddenHidesRoll: an appearance without a move time hides long notes.
  if (n->sudden_show < 1e29 && n->sudden_move >= 1e29 && note_is_long(n)) return 0;
  if (g->song_ms < n->time_ms - n->sudden_show * 1000.0) return 0;
  return branch_shown(&g->chart, &g->branch, n->branch, n->route);
}

static void chart_judge_shift(const OtpvLoadedChart* c, double now_ms,
                              double* out_x, double* out_y) {
  *out_x = 0.0;
  *out_y = 0.0;
  if (!c || c->judge_move_count <= 0) return;
  // JudgeShift.Link: each move starts where the previous ended; a move still running when
  // the next starts is cut at that start. Evaluate the latest move at or before now.
  double from_x = 0.0, from_y = 0.0;
  double result_x = 0.0, result_y = 0.0;
  double prev_start = 0.0, prev_dur = 0.0, prev_mx = 0.0, prev_my = 0.0;
  int have_prev = 0;
  for (int i = 0; i < c->judge_move_count; ++i) {
    const OtpvJudgeMove* m = &c->judge_moves[i];
    if (have_prev) {
      double reached = m->time_ms - prev_start;
      if (reached < 0.0) reached = 0.0;
      if (reached < prev_dur) prev_dur = reached;
      if (now_ms >= prev_start) {
        double pr = (prev_dur > 0.0 && now_ms < prev_start + prev_dur)
                        ? (now_ms - prev_start) / prev_dur : 1.0;
        result_x = from_x + pr * prev_mx;
        result_y = from_y + pr * prev_my;
      }
      from_x += prev_mx;
      from_y += prev_my;
    }
    prev_start = m->time_ms;
    prev_dur = m->duration_ms;
    prev_mx = m->move_x;
    prev_my = m->move_y;
    have_prev = 1;
  }
  if (have_prev && now_ms >= prev_start) {
    double pr = (prev_dur > 0.0 && now_ms < prev_start + prev_dur)
                    ? (now_ms - prev_start) / prev_dur : 1.0;
    result_x = from_x + pr * prev_mx;
    result_y = from_y + pr * prev_my;
  }
  // JudgeShift.Scale = 1920/1280 = 1.5; cut to whole design pixels.
  *out_x = (double)(long long)(result_x * 1.5);
  *out_y = (double)(long long)(result_y * 1.5);
}

static void draw_song_transition(const OtpvGame* g, float f, float info, int second);

// PauseMenuView.cs: left drawer over the HUD column (498 wide), dark shades above and below the
// unshaded lane band (240..588), header with title/song, Play section and 4 action rows.
static void draw_pause_drawer(const OtpvGame* g) {
  float slide = g->paused_t >= 0.18f ? 1.0f : g->paused_t / 0.18f;
  slide = 1.0f - (1.0f - slide) * (1.0f - slide);  // ease out
  const float x0 = -498.0f * (1.0f - slide);
  const uint32_t shade = OTPV_RGBA(7, 12, 24, 204);
  gfx_rect(0.0f, 0.0f, 960.0f, DSY(240.0f), shade);
  gfx_rect(0.0f, DSY(588.0f), 960.0f, 544.0f - DSY(588.0f), shade);
  // Drawer box; its left rounded side is off-screen like the source box's -36 stretch.
  gfx_round_rect(DSX(x0 - 36.0f), DSY(0.0f), DSW(534.0f), DSH(1080.0f), DSH(36.0f),
                 OTPV_RGB(13, 20, 36));
  const uint32_t ink = OTPV_RGB(244, 247, 251);
  const uint32_t muted = OTPV_RGB(159, 176, 204);
  const uint32_t section = OTPV_RGB(132, 150, 182);
  option_text_left(x0 + 36.0f, 42.0f, 40.0f, ink, "暂停");
  if (g->song_count > 0)
    option_text_left(x0 + 36.0f, 81.0f, 22.0f, muted, g->songs[g->sel_song].title);
  gfx_rect(DSX(x0), DSY(106.0f), DSW(498.0f), DSH(2.0f), OTPV_RGBA(255, 255, 255, 18));
  option_text_left(x0 + 30.0f, 131.0f, 22.0f, section, "演奏");
  const char* labels[4] = {
      "继续", "重新开始",
      g->practice_mode ? "切换到普通演奏" : "切换到练习模式",
      "返回选曲"};
  for (int i = 0; i < 4; ++i) {
    const float row_y = 142.0f + (float)i * 114.0f;
    const int sel = (g->pause_sel == i);
    const uint32_t bg = sel ? OTPV_RGBA(79, 216, 235, 46) : OTPV_RGBA(255, 255, 255, 9);
    gfx_round_rect(DSX(x0 + 30.0f), DSY(row_y), DSW(438.0f), DSH(102.0f), DSH(24.0f), bg);
    option_text_left(x0 + 60.0f, row_y + 51.0f, 34.0f, ink, labels[i]);
  }
  gfx_rect(DSX(x0), DSY(990.0f), DSW(498.0f), DSH(2.0f), OTPV_RGBA(255, 255, 255, 18));
  option_text_left(x0 + 30.0f, 1024.0f, 22.0f, ink, "↑↓ 选择　○ 确定　× 返回");
}

static void draw_kusudama(const OtpvGame* g) {
  if (!g->kusudama_active || !g->has_chart) return;
  const double now_s = g->song_ms * 0.001;
  const float shown = (float)(now_s - g->kusudama_first_s);
  const float hit = (float)(now_s - g->kusudama_last_s);
  const float popped = g->kusudama_popped ? (float)(now_s - g->kusudama_popped_s) : -1.0f;
  if (shown < 0.0f || (popped >= 0.816f)) return;
  // effects.rs ball::drop / caption / size / open / alpha
  float drop = 0.0f;
  if (shown < 0.25f) { float u = shown / 0.25f; drop = 1080.0f * u * (2.0f - u); }
  else if (shown < 0.33333f) { float u = (shown - 0.25f) / (0.33333f - 0.25f); drop = 1080.0f - 150.0f * u * u; }
  else drop = 930.0f;
  static const float sz_keys[4][2] = {{0.0f, 1.0f}, {0.1f, 1.05f}, {0.2f, 1.05f}, {0.3f, 1.0f}};
  const float sc = anim_curve(sz_keys, 4, hit);
  const int open_f = popped < 0.0f ? 0 : (int)fminf(4.0f, fmaxf(0.0f, ceilf(popped / 0.1f)));
  const float alpha = popped < 0.0f ? 1.0f : 1.0f - fminf(1.0f, fmaxf(0.0f, (popped - 0.666f) / 0.15f));
  const uint32_t tint = OTPV_RGBA(255, 255, 255, (uint32_t)(alpha * 255.0f));
  char kp[64];
  snprintf(kp, sizeof kp, "game/kusudama/kusudama/%d.png", open_f);
  const float w = 2040.0f * sc, h = 1872.0f * sc;
  sel_tex(kp, 960.0f - w * 0.5f, -1527.0f + 936.0f - h * 0.5f + drop, w, h, tint);
  const float ct = shown - 0.33333f;
  float moved = 0.0f;
  if (ct > 0.0f && ct < 0.11667f) { float u = ct / 0.11667f; moved = -420.0f * u * (2.0f - u); }
  else if (ct >= 0.11667f && ct < 0.23334f) { float u = (ct - 0.11667f) / 0.11667f; moved = -420.0f + 60.0f * u * (2.0f - u); }
  else if (ct >= 0.23334f) moved = -360.0f;
  const float ph = fmodf(fmaxf(0.0f, shown), 1.0f);
  const float bob = 120.0f * (ph < 0.5f ? ph : 1.0f - ph);
  const float cap_a = fminf(fminf(1.0f, fmaxf(0.0f, ct / 0.08333f)),
                            popped < 0.0f ? 1.0f : 1.0f - fminf(1.0f, popped / 0.2f));
  sel_tex("game/kusudama/renda.png", 780.0f, 420.0f + moved + bob, 360.0f, 144.0f,
          OTPV_RGBA(255, 255, 255, (uint32_t)(cap_a * 255.0f)));
  if (shown >= 0.33333f && popped < 0.0f && g->kusudama_rem > 0) {
    char kb[16];
    const int kn = snprintf(kb, sizeof kb, "%d", g->kusudama_rem);
    const float grown = text_stretch(hit);
    GfxTexture* kt = skin_get("game/kusudama/counter.png");
    if (kt) {
      const float cw = (float)gfx_texture_width(kt) / 10.0f, ch = (float)gfx_texture_height(kt);
      for (int i = 0; i < kn; ++i) {
        const int d = kb[i] - '0';
        const float lx = 960.0f - (float)kn * 120.0f + (float)i * 240.0f;
        gfx_texture_draw_uv(kt, (float)d * cw, 0.0f, cw, ch, DSX(lx),
                            DSY(219.0f - grown), DSW(240.0f), DSH(312.0f + grown), WHITE);
      }
    }
  }
}

// EndingView.cs + Ending.prefab: the crown's ending clip (26 Image layers) over the stopped
// play screen. The keyframe data is baked from Ending{Fail,Clear,FullCombo,Donderful}.anim by
// port/tools/ending_bake.py into ending_clips.h; clip lengths 3.0 s / 5.4166665 s.
static float otpv_end_dequant(int ch, int v) {
  switch (ch) {
    case OTPV_END_CH_ALPHA:
    case OTPV_END_CH_PIVX:
    case OTPV_END_CH_PIVY:
      return (float)v / 1000.0f;
    case OTPV_END_CH_SCAX:
    case OTPV_END_CH_SCAY:
      return (float)v / 256.0f;
    case OTPV_END_CH_ROT:
    case OTPV_END_CH_POSX:
    case OTPV_END_CH_POSY:
    case OTPV_END_CH_SIZEW:
    case OTPV_END_CH_SIZEH:
      return (float)v / 8.0f;
    default:
      return (float)v;  // ENABLED / SPRITE / MAT
  }
}

float otpv_ending_sample(const OtpvEndClip* clip, int layer, int ch, float t) {
  const OtpvEndCurve c = clip->curves[layer][ch];
  if (c.n <= 0 || !c.keys) return 0.0f;
  const int tq = (int)(t * 240.0f + (t >= 0.0f ? 0.5f : -0.5f));
  // clamp to the first / last key (m_PreInfinity / m_PostInfinity = constant)
  if (tq <= c.keys[0]) return otpv_end_dequant(ch, c.keys[1]);
  const int last = (c.n - 1) * 2;
  if (tq >= c.keys[last]) return otpv_end_dequant(ch, c.keys[last + 1]);
  int i = 0;
  while (2 * i + 2 < last && c.keys[2 * i + 2] <= tq) i += 1;  // step to the segment start
  if (c.step) return otpv_end_dequant(ch, c.keys[2 * i + 1]);
  const int t0 = c.keys[2 * i], v0 = c.keys[2 * i + 1];
  const int t1 = c.keys[2 * i + 2], v1 = c.keys[2 * i + 3];
  const float u = (t1 > t0) ? (float)(tq - t0) / (float)(t1 - t0) : 0.0f;
  return otpv_end_dequant(ch, v0 + (int)((v1 - v0) * u));
}

static void draw_ending(const OtpvGame* g) {
  // EndingView.cs / ClipSampler.cs: the clip's own 26 layers, switched on/off and faded by their
  // keyframes; there is no extra global fade and no black wipe (the result scene fades itself in).
  const float t = g->ending_t;
  const OtpvEndClip* clip = &otpv_end_clips[g->ending_crown & 3];
  for (int li = 0; li < OTPV_END_NLAYERS; ++li) {
    if (otpv_ending_sample(clip, li, OTPV_END_CH_ENABLED, t) < 0.5f) continue;
    const int sp = (int)otpv_ending_sample(clip, li, OTPV_END_CH_SPRITE, t);
    if (sp < 0 || sp >= OTPV_END_NSPRITES) continue;
    const float a = otpv_ending_sample(clip, li, OTPV_END_CH_ALPHA, t);
    if (a <= 0.004f) continue;
    GfxTexture* tex = skin_get(otpv_end_sprites[sp]);
    if (!tex) continue;
    // RectTransform: rect = sizeDelta * localScale, placed by anchoredPosition around the pivot,
    // rotated by localEulerAngles.z; the Image stretches the sprite into the rect.
    float w = otpv_ending_sample(clip, li, OTPV_END_CH_SIZEW, t) *
              otpv_ending_sample(clip, li, OTPV_END_CH_SCAX, t);
    float h = otpv_ending_sample(clip, li, OTPV_END_CH_SIZEH, t) *
              otpv_ending_sample(clip, li, OTPV_END_CH_SCAY, t);
    if (w < 0.5f || h < 0.5f) continue;
    const float px = otpv_ending_sample(clip, li, OTPV_END_CH_POSX, t);
    const float py = otpv_ending_sample(clip, li, OTPV_END_CH_POSY, t);
    const float pvx = otpv_ending_sample(clip, li, OTPV_END_CH_PIVX, t);
    const float pvy = otpv_ending_sample(clip, li, OTPV_END_CH_PIVY, t);
    const float th = otpv_ending_sample(clip, li, OTPV_END_CH_ROT, t) * 0.0174532924f;
    const float cs = cosf(th), sn = sinf(th);
    // Unity local corners about the pivot (y up), then into the 1920x1080 design (y down).
    const float ox = OTPV_END_ROOT_X + px, oy = OTPV_END_ROOT_Y - py;
    const float x0 = -pvx * w, x1 = (1.0f - pvx) * w;
    const float y0 = -pvy * h, y1 = (1.0f - pvy) * h;
    const float lxx[4] = {x0, x1, x1, x0};
    const float lyy[4] = {y0, y0, y1, y1};
    float xy[8], uv[8];
    const float tw = (float)gfx_texture_width(tex), tth = (float)gfx_texture_height(tex);
    for (int k = 0; k < 4; ++k) {
      const float rx = lxx[k] * cs - lyy[k] * sn;
      const float ry = lxx[k] * sn + lyy[k] * cs;
      xy[2 * k] = DSX(ox + rx);
      xy[2 * k + 1] = DSY(oy - ry);
      uv[2 * k] = (k == 1 || k == 2) ? tw : 0.0f;
      uv[2 * k + 1] = (k == 0 || k == 1) ? tth : 0.0f;
    }
    const int mat = (int)otpv_ending_sample(clip, li, OTPV_END_CH_MAT, t);
    gfx_set_blend(mat > 0 ? GFX_BLEND_ADD : GFX_BLEND_ALPHA);
    gfx_texture_draw_quad(tex, xy, uv,
                          OTPV_RGBA(255, 255, 255, (uint32_t)(a * 255.0f)));
    gfx_set_blend(GFX_BLEND_ALPHA);
  }
}

// BranchLaneView with BranchChange.anim (NoteLane.prefab BranchIndicator): the route's colour on the
// lane, its label, and on a change the old label leaving, the new one arriving from the side the
// route changed to, and a level-up or level-down badge above the drum.
static void draw_branch_lane(const OtpvGame* g, float lane_top, uint32_t background) {
  static const char* const labels[3] = {"game/branch/normal.png", "game/branch/expert.png",
                                        "game/branch/master.png"};
  static const float previous_y[3][2] = {{0.0f, 0.0f}, {0.1f, 30.0f}, {0.233f, -75.0f}};
  static const float current_y[3][2] = {{0.0f, 105.0f}, {0.1f, 105.0f}, {0.233f, 0.0f}};
  static const float previous_a[3][2] = {{0.0f, 1.0f}, {0.1f, 1.0f}, {0.233f, 0.0f}};
  static const float current_a[3][2] = {{0.0f, 0.0f}, {0.1f, 0.0f}, {0.233f, 1.0f}};
  static const float background_a[3][2] = {{0.0f, 0.0f}, {0.1f, 0.0f}, {0.1665f, 1.0f}};  // of its 0.5
  static const float badge_a[4][2] = {{0.0f, 0.0f}, {0.116f, 1.0f}, {1.276f, 1.0f}, {1.392f, 0.0f}};
  static const float badge_s[3][2] = {{0.0f, 1.0f}, {0.116f, 1.2f}, {0.232f, 1.0f}};
  const float t = g->lane_animating ? (float)((g->song_ms - g->lane_changed_ms) * 0.001) : 10.0f;
  const float dir = g->lane_route > g->lane_prev_route ? 1.0f : -1.0f;
  const float label_y = lane_top + 64.5f;

  if (g->lane_route != OTPV_ROUTE_NORMAL) {
    const uint32_t a = (uint32_t)((float)(background >> 24) * anim_curve(background_a, 3, t) + 0.5f);
    sel_tex(g->lane_route == OTPV_ROUTE_MASTER ? "game/branch/master_bg.png" : "game/branch/expert_bg.png",
            498.0f, lane_top + 7.0f, 1422.0f, 200.0f, OTPV_RGBA(255, 255, 255, a));
  }
  if (g->lane_animating) {
    const float s = anim_curve(badge_s, 3, t);
    sel_tex(dir > 0.0f ? "game/branch/level_up.png" : "game/branch/level_down.png", 376.5f - 132.0f * s,
            lane_top - 42.0f - 42.0f * s, 264.0f * s, 84.0f * s,
            OTPV_RGBA(255, 255, 255, (uint32_t)(255.0f * anim_curve(badge_a, 4, t) + 0.5f)));
    if (t < 0.233f)
      sel_tex(labels[g->lane_prev_route], 1606.5f, label_y + dir * anim_curve(previous_y, 3, t), 264.0f, 84.0f,
              OTPV_RGBA(255, 255, 255, (uint32_t)(255.0f * anim_curve(previous_a, 3, t) + 0.5f)));
  }
  sel_tex(labels[g->lane_route], 1606.5f, label_y + dir * anim_curve(current_y, 3, t), 264.0f, 84.0f,
          OTPV_RGBA(255, 255, 255, (uint32_t)(255.0f * anim_curve(current_a, 3, t) + 0.5f)));
}

static void render_play(const OtpvGame* g) {
  // Stage: OurTaikoPlay's own .otanim backdrop (header band crossfades to the clear clip).
  gfx_grad_v(0, 0, 960, 544, OTPV_RGB(146, 66, 58), OTPV_RGB(84, 32, 40), 18);
  // StageView.Show: Gauge = GaugePoints / (MaximumPoints * ClearThreshold) = Points / ClearPoints;
  // Clear = SoulGauge.IsClear (the same current-gauge test the header/scene crossfade uses).
  {
    const double clear_points = (double)clear_cells(g) * 200.0;
    const int play_clear = g->gauge >= clear_points;
    stage_draw_ex(g->song_ms / 1000.0, g->cur_bpm, g->gauge / clear_points, g->stage_clear_alpha,
                  play_clear, g->gauge >= 10000.0);
  }

  const float LANE_TOP_D = 276.0f, LANE_H_D = 264.0f, LANE_LEFT_D = 498.0f;
  const float JUDGE_X_D = 618.0f, JUDGE_Y_D = 386.0f;
  const float NOTE = 192.0f;
  const double now_ms = g->song_ms;
  double judge_dx = 0.0, judge_dy = 0.0;
  chart_judge_shift(&g->chart, now_ms, &judge_dx, &judge_dy);
  const float judge_x = JUDGE_X_D + (float)judge_dx;
  const float judge_y = JUDGE_Y_D + (float)judge_dy;
  // NoteExpression.cs Frame(beat, combo, openStart, fastStart, angryStart): below 10 combo the
  // notes rest; each tier (10/50/100) starts on its threshold note's beat rounded up and every
  // note opens and closes its mouth together -- per 2 beats at 10 combo, per 4 at 50 and 100
  // (the 100-combo open face is the angry one). The beat is PlaySession.BeatAt.
  int face = 0;  // 0 Rest, 1 Open, 2 Angry, 3 Closed
  {
    const double beat = branch_beat_at(&g->chart, now_ms);
    double start = 0.0; int per_beat = 0, tier_face = 0;
    if (g->combo >= 100 && !isnan(g->expr_angry_start) && beat >= g->expr_angry_start) {
      start = g->expr_angry_start; per_beat = 4; tier_face = 2;
    } else if (g->combo >= 50 && !isnan(g->expr_fast_start) && beat >= g->expr_fast_start) {
      start = g->expr_fast_start; per_beat = 4; tier_face = 1;
    } else if (g->combo >= 10 && !isnan(g->expr_open_start) && beat >= g->expr_open_start) {
      start = g->expr_open_start; per_beat = 2; tier_face = 1;
    }
    if (per_beat > 0) {
      const int step = (int)floor((beat - start + 1e-7) * per_beat);
      face = (step % 2 == 0) ? tier_face : 3;
    }
  }

  // Song title / subtitle top-right
  if (g->song_count > 0) {
    const OtpvSongEntry* s = &g->songs[g->sel_song];
    const char* lines[]={s->title,visible_subtitle(s->subtitle)};
    for(int j=0;j<2;++j) {
      float size=j?36:57;
      int face=j?GFX_FONT_UI:GFX_FONT_TITLE;
      gfx_set_font(face);
      float w=fminf(1170,gfx_text_width(size/36,lines[j])*2);
      sel_text_fit(1878-w/2,j?125:66,size,1170,WHITE,1,face,lines[j]);
    }
    gfx_set_font(GFX_FONT_UI);
    // 3D Don (DonLaneDriver): its 640x640 area stands at lane (248,29) = design (-72,-207),
    // drawn over the header and under the lane. While it holds a balloon it moves to the
    // balloon spot above the lane and is drawn after the lane foreground (see below).
    if (!don3d_holding_balloon()) don3d_draw();
    // Play.Single.unity: PauseButton (24,0) 72x72.
    dtex_r("ui/material_symbols/pause_circle.png", 24.0f, 0.0f, 72.0f, 72.0f);
  }

  // Lane strip. #LANE_ALPHA (PlayerLane.ShowLaneAlpha) fades it together with the tints drawn on it,
  // the branch route's and GOGO's; the notes, the judge circle and the HUD stay.
  const float lane_alpha = (float)branch_lane_alpha_at(&g->chart, now_ms);
  const uint32_t half_tint = OTPV_RGBA(255, 255, 255, (uint32_t)(128.0f * lane_alpha + 0.5f));
  {
    GfxTexture* lb = skin_get(LANE_BG);
    if (lb) {
      gfx_texture_draw_uv(lb, 3.0f, 0.0f, (float)gfx_texture_width(lb) - 6.0f,
                          (float)gfx_texture_height(lb), DSX(LANE_LEFT_D), DSY(LANE_TOP_D),
                          DSW(1920.0f - LANE_LEFT_D), DSH(LANE_H_D),
                          OTPV_RGBA(255, 255, 255, (uint32_t)(255.0f * lane_alpha + 0.5f)));
    }
    // The strip behind the left cover stays dark.
    gfx_rect(0, DSY(LANE_TOP_D), DSX(LANE_LEFT_D), DSH(LANE_H_D), OTPV_RGB(23, 23, 23));
  }

  if (g->chart.has_branch) draw_branch_lane(g, LANE_TOP_D, half_tint);

  if (g->gogo_active) {
    static const float gogo_h[2][2] = {{0.0f, 0.0f}, {0.1334f, 1.0f}};
    const float gh = 195.0f * anim_curve(gogo_h, 2, g->gogo_timer);
    if (gh > 0.5f) {
      sel_tex("game/gogo_time/lane_effect.png", 496.0f, LANE_TOP_D + 109.5f - gh * 0.5f,
              1424.0f, gh, half_tint);
    }
  }

  // Judge circle
  dtex_r("game/lane/lane_hit_circle.png", judge_x - 108.0f, judge_y - 108.0f, 216.0f, 216.0f);

  // GOGO fire (8 cels of 440x440 in a 4x2 sheet). GogoEntry.anim (upstream): Fire scale
  // 1.351 -> 3.474 (0..0.03334) holds to 0.06668 -> 1.351 (0.3334); alpha .699 -> .82 -> .699.
  if (g->gogo_active) {
    GfxTexture* fire = skin_get("game/gogo_time/fire.png");
    if (fire) {
      static const float fire_sc[4][2] = {
          {0.0f, 1.351f}, {0.03334f, 3.474f}, {0.06668f, 3.474f}, {0.3334f, 1.351f}};
      static const float fire_a[4][2] = {
          {0.0f, 0.699f}, {0.03334f, 0.82f}, {0.06668f, 0.82f}, {0.3334f, 0.699f}};
      const int cel = ((int)(g->gogo_timer / 0.03334f)) % 8;
      const float side = 440.0f * anim_curve(fire_sc, 4, g->gogo_timer);
      const uint32_t fa = (uint32_t)(anim_curve(fire_a, 4, g->gogo_timer) * 255.0f);
      // NoteLane.prefab GogoEffects/Fire: (626,-109) 440x440, pivot centre -> design centre
      // (626, lane top + 109). It is a fixed child of the lane, not moved by the judge shift.
      gfx_texture_draw_uv(fire, (float)(cel % 4) * 440.0f, (float)(cel / 4) * 440.0f, 440.0f,
                          440.0f, DSX(626.0f - side * 0.5f),
                          DSY(LANE_TOP_D + 109.0f - side * 0.5f), DSW(side), DSH(side),
                          OTPV_RGBA(255, 255, 255, fa));
    }
  }

  // Fireworks under the lane when GOGO starts (30 frames at 60 fps, six positions).
  if (g->gogo_timer >= 0.0f && g->gogo_timer < 0.5f) {
    const int cel = (int)(g->gogo_timer / 0.01667f);
    if (cel >= 0 && cel < 30) {
      char epath[64];
      snprintf(epath, sizeof epath, "game/gogo_time/explosion/explosion_%d.png", cel);
      // NoteLane.prefab GogoEffects/Explosions/Burst0..5: (152,-729) (480,-726) (800,-726)
      // (1120,-726) (1440,-726) (1768,-729), 392x762 pivot centre, under Explosions (0,276).
      // Relative to the lane top-left: centres y 729 (ends) / 726 (middle), x 152..1768.
      static const float px[6] = {152.0f, 480.0f, 800.0f, 1120.0f, 1440.0f, 1768.0f};
      static const float py[6] = {729.0f, 726.0f, 726.0f, 726.0f, 726.0f, 729.0f};
      for (int i = 0; i < 6; ++i)
        dtex_r(epath, px[i] - 196.0f, py[i] - 381.0f, 392.0f, 762.0f);
    }
  }

  // Bar lines and notes (NoteScroll.cs). NoteLane.prefab masks nothing: what is left of the lane goes
  // under the player's cover, and a note moved up or down leaves the lane.
  const float note_speed = (g->opt_speed > 0) ? (float)g->opt_speed / 10.0f : 1.0f;
  if (g->hit_timer > 0.0f && (g->last_judge == 1 || g->last_judge == 2)) {
    const float t = 0.35f - g->hit_timer;
    const int big = note_is_big(g->last_hit_kind);
    const char* f = (g->last_judge == 1)
                        ? (big ? "game/hit_effect/hit_effect_good_big.png" : "game/hit_effect/hit_effect_good.png")
                        : (big ? "game/hit_effect/hit_effect_ok_big.png" : "game/hit_effect/hit_effect_ok.png");
    // HitFace.anim (upstream a7a5480): alpha 1 at the hit, linear to 0 at 0.2833 s, clip ends.
    if (t < 0.2833f) {
      const float a = 1.0f - t / 0.2833f;
      dtex_uv(f, 0.0f, 0.0f, 216.0f, 216.0f, judge_x - 108.0f, judge_y - 108.0f, 216.0f, 216.0f,
              OTPV_RGBA(255, 255, 255, (uint32_t)(a * 255.0f)));
    }
  }

  if (g->has_chart) {
    const LaneClock clock = lane_clock(&g->chart, now_ms, note_speed);
    for (int i = 0; i < g->chart.bar_count; ++i) {
      const OtpvBar* b = &g->chart.bars[i];
      if (!b->visible || !branch_shown(&g->chart, &g->branch, b->branch, b->route)) continue;
      float x, y;
      lane_place(&clock, b->scroll_mode, b->scroll, b->scroll_y, b->bpm, b->branch < 0 ? 0 : b->route,
                 b->time_ms, b->clock16, b->time_ms, b->clock16, 0.0, &x, &y);
      x += judge_x;
      y += judge_y;
      if (x < LANE_LEFT_D || x > 1920) continue;
      // NoteLaneRenderer: a route's first bar line is twice as wide and yellow.
      const float w = b->branch_start ? 6.0f : 3.0f;
      gfx_rect(DSX(x - w * 0.5f), DSY(y - 96.0f), DSW(w), DSH(200.0f),
               b->branch_start ? OTPV_RGBA(255, 204, 51, 204) : OTPV_RGBA(255, 255, 255, 89));
    }
    for (int i = g->chart.note_count-1; i >= 0; --i) {
      const OtpvNote* n = &g->chart.notes[i];
      if (!note_alive(g, n)) continue;
      float x, ny, tail_x, tail_y;
      note_place(&clock, n, &x, &ny, &tail_x, &tail_y);
      x += judge_x; tail_x += judge_x;
      ny += judge_y; tail_y += judge_y;
      const char* head = NULL;
      switch (n->kind) {
        case OTPV_NOTE_DON: head = "Note1"; break;
        case OTPV_NOTE_KA: head = "Note2"; break;
        case OTPV_NOTE_BIG_DON: head = "Note3"; break;
        case OTPV_NOTE_BIG_KA: head = "Note4"; break;
        case OTPV_NOTE_MINE: head = "Note12"; break;
        case OTPV_NOTE_KADON: head = "Note16"; break;
        default: break;
      }
      const double leftmost = head ? x : (x < tail_x ? x : tail_x);
      const double rightmost = head ? x : (x > tail_x ? x : tail_x);
      if (rightmost < -240.0 || leftmost > 2160.0) continue;
      if (n->kind == OTPV_NOTE_BALLOON || n->kind == OTPV_NOTE_KUSUDAMA) {
        float cx = now_ms >= n->time_ms ? judge_x : (float)x;
        if (now_ms >= n->time_ms) ny = judge_y;
        float shift = n->kind == OTPV_NOTE_BALLOON ? NOTE*12/128 : 0;
        if (!n->roll_hits && shift) {
          atlas_sprite(NOTES_ATLAS,"BalloonTail",cx+NOTE*.5f-shift,ny-NOTE*.5f,WHITE);
        }
        if (shift || !n->roll_hits)
          atlas_sprite(NOTES_ATLAS,face_sprite(shift ? "Note7" : "Note9", face, 0),cx-NOTE*.5f-shift,ny-NOTE*.5f,WHITE);
        continue;
      }
      if (head) {
        atlas_sprite(NOTES_ATLAS, face_sprite(head, face, note_is_big(n->kind)), (float)x - NOTE * 0.5f,
                     ny - NOTE * 0.5f, WHITE);
        continue;
      }
      const char* head_name = "Note5";
      if (n->kind == OTPV_NOTE_BIG_ROLL) head_name = "Note6";
      if (n->kind == OTPV_NOTE_ROLL || n->kind == OTPV_NOTE_BIG_ROLL) {
        const char* body = (n->kind == OTPV_NOTE_BIG_ROLL) ? "RollBodyBig" : "RollBodySmall";
        const char* tail = (n->kind == OTPV_NOTE_BIG_ROLL) ? "RollTailBig" : "RollTailSmall";
        const SpriteRect* rb = note_sprite(body);
        if (rb && tail_x > x) {
          // NoteLaneRenderer: the strip is span + size.y/128 wide (drumroll_width_offset overlap).
          const float overlap = NOTE / 128.0f;
          dtex_uv(NOTES_ATLAS, rb->x, rb->y, rb->w, rb->h, (float)x,
                  ny - NOTE * 0.5f, tail_x - x + overlap, NOTE, WHITE);
        }
        atlas_sprite(NOTES_ATLAS, tail, tail_x, tail_y - NOTE * 0.5f, WHITE);
      }
      atlas_sprite(NOTES_ATLAS, face_sprite(head_name, face, n->kind == OTPV_NOTE_BIG_ROLL),
                   (float)x - NOTE * 0.5f, ny - NOTE * 0.5f, WHITE);
    }
    // Draw all moji captions after notes so neighbouring notes never cover them.
    for (int i = g->chart.note_count-1; i >= 0; --i) {
      const OtpvNote* n = &g->chart.notes[i];
      if (!note_alive(g, n)) continue;
      float x, y, tail_x, tail_y;
      note_place(&clock, n, &x, &y, &tail_x, &tail_y);
      if (n->kind == OTPV_NOTE_BALLOON || n->kind == OTPV_NOTE_KUSUDAMA) {
        if (n->roll_hits) continue;
        if (now_ms >= n->time_ms) x = y = 0.0f;
      }
      note_caption(n, judge_x + x, judge_y + y, judge_x + tail_x, judge_y + tail_y);
    }
  }

  // Left cover, difficulty emblem, hit ring, drum (DrumSqueeze.anim + mirrored right-half flashes)
  dtex_r(LANE_COVER, 0.0f, LANE_TOP_D, 498.0f, 264.0f);
  {
    // ModifierBadgeView (Player::draw_modifiers, Nijiiro mod_badge_grid at (170,77), 44 px cells,
    // 3 columns): auto first, then speed (only above x1.0, the badge of the nearest lower
    // SpeedBadgeValue), doron, abekobe, and kimagure/detarame. Sizes are the sprites' own.
    const char* bd[6];
    int nb = 0;
    if (g->auto_play) bd[nb++] = SEL "mod_auto.png";
    if (g->opt_speed > 10) {
      static const int sbv[14] = {11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 25, 30, 35, 40};
      static const char* const sbd[14] = {
          "game/lane/mod_speed_x1_1.png", "game/lane/mod_speed_x1_2.png",
          "game/lane/mod_speed_x1_3.png", "game/lane/mod_speed_x1_4.png",
          "game/lane/mod_speed_x1_5.png", "game/lane/mod_speed_x1_6.png",
          "game/lane/mod_speed_x1_7.png", "game/lane/mod_speed_x1_8.png",
          "game/lane/mod_speed_x1_9.png", "game/lane/mod_speed_x2.png",
          "game/lane/mod_speed_x2_5.png", "game/lane/mod_speed_x3.png",
          "game/lane/mod_speed_x3_5.png", "game/lane/mod_speed_x4.png"};
      int best = -1;
      for (int i = 0; i < 14; ++i) if (sbv[i] <= g->opt_speed) best = i;
      if (best >= 0) bd[nb++] = sbd[best];
    }
    if (g->opt_display) bd[nb++] = "game/lane/mod_doron.png";
    if (g->opt_inverse) bd[nb++] = "game/lane/mod_abekobe.png";
    if (g->opt_random == 1) bd[nb++] = "game/lane/mod_kimagure.png";
    else if (g->opt_random == 2) bd[nb++] = "game/lane/mod_detarame.png";
    for (int i = 0; i < nb; ++i) {
      GfxTexture* bt = skin_get(bd[i]);
      if (!bt) continue;
      dtex_r(bd[i], 170.0f + (float)(i % 3) * 44.0f,
             LANE_TOP_D + 77.0f + (float)(i / 3) * 44.0f, (float)gfx_texture_width(bt),
             (float)gfx_texture_height(bt));
    }
  }
  {
    GfxTexture* ld = skin_get("game/lane/lane_difficulty.png");
    if (ld) {
      const int cid = (g->has_chart && g->chart.course_id >= 0 && g->chart.course_id <= 4) ? g->chart.course_id : 3;
      gfx_texture_draw_uv(ld, 0.0f, (float)cid * 96.0f, 132.0f, 96.0f, DSX(29.0f), DSY(LANE_TOP_D + 70.0f),
                          DSW(132.0f), DSH(96.0f), WHITE);
    }
  }
  // Outer hit ring, over the cover and under the drum (LaneForeground; HitRing.prefab uses UI Additive.mat): 4 cels of 336x336, first 0.2 s.
  if (g->hit_timer > 0.0f && (g->last_judge == 1 || g->last_judge == 2)) {
    const float t = 0.35f - g->hit_timer;
    const int big = note_is_big(g->last_hit_kind);
    // HitRingGood/Ok: 0.2 s clip, cels at 0/0.0545/0.0727/0.0909, alpha 1 to 0.1667 then to 0.
    // HitRingGoodBig/OkBig: 0.25 s clip, cels at 0/0.04/0.06/0.08, alpha 1 to 0.15 then to 0.
    const float ring_dur = big ? 0.25f : 0.2f;
    if (t < ring_dur) {
      const char* sheet;
      if (g->last_judge == 1)
        sheet = big ? "game/hit_effect/outer_good_big.png" : "game/hit_effect/outer_good.png";
      else
        sheet = big ? "game/hit_effect/outer_ok_big.png" : "game/hit_effect/outer_ok.png";
      const int cel = big ? (t < 0.04f ? 0 : t < 0.06f ? 1 : t < 0.08f ? 2 : 3)
                          : (t < 0.0545f ? 0 : t < 0.0727f ? 1 : t < 0.0909f ? 2 : 3);
      const float hold = big ? 0.15f : 0.1667f;
      float a = (t < hold) ? 1.0f : 1.0f - (t - hold) / (ring_dur - hold);
      if (a < 0.0f) a = 0.0f;
      // HitRingView: a large hit scales the ring .4 -> 1 over 0.05 s about the judge.
      const float rs = big ? (t < 0.05f ? 0.4f + 0.6f * (t / 0.05f) : 1.0f) : 1.0f;
      const float rw = 336.0f * rs;
      gfx_set_blend(GFX_BLEND_ADD);
      dtex_uv(sheet, (float)(cel * 336), 0.0f, 336.0f, 336.0f, judge_x - rw * 0.5f,
              judge_y - rw * 0.5f, rw, rw, OTPV_RGBA(255, 255, 255, (uint32_t)(a * 255.0f)));
      gfx_set_blend(GFX_BLEND_ALPHA);
    }
    // HitRingView rays: a large hit adds radial flashes -- first 0..0.1167 s (.575 -> 1, fading),
    // then a good-only echo 0.1..0.3 s (.247 -> .856). outer_effect_good/ok.png.
    if (big) {
      const char* ray = g->last_judge == 1 ? "game/hit_effect/outer_effect_good.png"
                                           : "game/hit_effect/outer_effect_ok.png";
      gfx_set_blend(GFX_BLEND_ADD);
      if (t >= 0.0f && t < 0.1167f) {
        const float u = t / 0.1167f;
        const float s = (0.575f + 0.425f * (u * (2.0f - u))) * 336.0f;
        const float ra = (0.1167f - t) / 0.05f;
        if (ra > 0.0f)
          dtex_uv(ray, 0.0f, 0.0f, 336.0f, 336.0f, judge_x - s * 0.5f, judge_y - s * 0.5f, s, s,
                  OTPV_RGBA(255, 255, 255, (uint32_t)(fminf(1.0f, ra) * 255.0f)));
      }
      if (g->last_judge == 1 && t >= 0.1f && t < 0.3f) {
        const float u = (t - 0.1f) / 0.2f;
        const float s = (0.247f + 0.609f * (u * (2.0f - u))) * 336.0f;
        const float ra = 1.0f - fabsf(t - 0.2f) / 0.1f;
        if (ra > 0.0f)
          dtex_uv(ray, 0.0f, 0.0f, 336.0f, 336.0f, judge_x - s * 0.5f, judge_y - s * 0.5f, s, s,
                  OTPV_RGBA(255, 255, 255, (uint32_t)(fminf(1.0f, ra) * 255.0f)));
      }
      gfx_set_blend(GFX_BLEND_ALPHA);
    }
  }
  {
    // NoteLane.prefab "Drum": a static 276x304 picture at (262, LaneTop-18), pivot top-left. It
    // never scales -- DrumSqueeze belongs to the bottom touch DrumPad, which this screen has none
    // of. The don/ka overlays are LaneViews.drumFlashes: each plays DrumFlash.anim (enabled for
    // 0.12 s) from its own hit; the right pair is the left's mirrored.
    const float dx = 262.0f, dy = LANE_TOP_D - 18.0f, dw = 276.0f, dh = 304.0f;
    dtex_r("game/lane/drum.png", dx, dy, dw, dh);
    if (g->flash_l_don > 0.0f) dtex_r("game/lane/drum_don.png", dx, dy, dw, dh);
    if (g->flash_r_don > 0.0f) sel_flip("game/lane/drum_don.png", dx, dy, dw, dh, 1, WHITE);
    if (g->flash_l_ka > 0.0f) dtex_r("game/lane/drum_kat.png", dx, dy, dw, dh);
    if (g->flash_r_ka > 0.0f) sel_flip("game/lane/drum_kat.png", dx, dy, dw, dh, 1, WHITE);
  }

  // Don holding a balloon (DonLaneDriver.Stand): over the lane, notes and lane foreground and
  // under the HUD, at the balloon spot.
  if (don3d_holding_balloon()) don3d_draw();


  // Combo
  if (g->combo >= 10) {
    const char* sheet = (g->combo >= 100) ? "game/combo/counter_gold.png"
                      : (g->combo >= 50) ? "game/combo/counter_100.png"
                      : "game/combo/counter.png";
    char buf[16];
    snprintf(buf, sizeof buf, "%d", g->combo);
    const int n = (int)strlen(buf);
    GfxTexture* ct = skin_get(sheet);
    if (ct) {
      const float st = g->combo_pop > 0.0f ? (1.0f - g->combo_pop) / 7.0f : 1.0f;
      const float grown = text_stretch(st);
      for (int i = 0; i < n; ++i) {
        const int d = buf[i] - '0';
        const float lx = 401.0f - (float)n * 26.0f + (float)i * 52.0f - 6.0f;
        gfx_texture_draw_uv(ct, (float)d * 64.0f, 0.0f, 64.0f, 80.0f, DSX(lx),
                            DSY(LANE_TOP_D + 58.0f - grown), DSW(64.0f), DSH(80.0f + grown), WHITE);
      }
    }
    dtex_r(g->combo >= 100 ? "game/combo/combo_100_ja.png" : "game/combo/combo_ja.png",
           320.0f, LANE_TOP_D + 136.0f, 160.0f, 40.0f);
    // ComboGlimmer.anim: 3 staggered rows of additive gleams rising over combo >= 100.
    if (g->combo >= 100) {
      static const float gl_pos[3][2] = {{17.5f, 0.0f}, {-20.0f, 30.0f}, {55.0f, 30.0f}};
      static const float gl_a[2][2] = {{0.086f, 1.0f}, {0.25f, 0.0f}};
      const double sec = g->song_ms > 0.0 ? g->song_ms * 0.001 : 0.0;
      gfx_set_blend(GFX_BLEND_ADD);
      for (int row = 0; row < 3; ++row) {
        const float t = (float)fmod(sec - (double)row / 6.0 + 6.0, 0.5);
        const float a = anim_curve(gl_a, 2, t);
        if (a <= 0.01f) continue;
        // ComboGlimmer.anim Row0/Rise: m_AnchoredPosition.y climbs 0..14 over 0.2334 s
        // (60 px/s), falls back to 0 by 0.25 s and stays there; rows 1/2 repeat it 1/6 s and
        // 1/3 s later (the loop is 0.5 s).
        const float rise = t < 0.2334f ? 60.0f * t
                         : t < 0.25f ? 14.0f * (0.25f - t) / 0.01667f : 0.0f;
        const uint32_t gt = OTPV_RGBA(255, 255, 255, (uint32_t)(a * 255.0f));
        for (int k = 0; k < 3; ++k) {
          sel_tex("game/combo/gleam.png", 320.0f + gl_pos[row][0] + (float)k * 52.0f,
                  LANE_TOP_D + 39.0f + gl_pos[row][1] - rise, 24.0f, 24.0f, gt);
        }
      }
      gfx_set_blend(GFX_BLEND_ALPHA);
    }
  }

  // Judge image (hit_effect/judge_*.png) over the judge (0.25 s, TextStretch upward pop).
  if (g->judge_timer > 0.20f && g->last_judge > 0) {
    const char* img = (g->last_judge == 1) ? "game/hit_effect/judge_good.png"
                    : (g->last_judge == 2) ? "game/hit_effect/judge_ok.png"
                    : "game/hit_effect/judge_bad.png";
    const float t = 0.45f - g->judge_timer;
    const float h = 80.0f * (1.0f + text_stretch(t) / 80.0f);
    // JudgmentFade.anim (upstream): alpha holds 1 until 0.1667 s, then fades to 0 by 0.25 s.
    const float fade = (t < 0.1667f) ? 1.0f : fmaxf(0.0f, 1.0f - (t - 0.1667f) / 0.0833f);
    const uint32_t a = (uint32_t)(fade * 255.0f);
    sel_tex(img, judge_x - 72.0f, judge_y - 90.0f - h, 144.0f, h, OTPV_RGBA(255, 255, 255, a));
  }

  // Combo called out on a scroll at 50 and each hundred (ComboAnnounceView).
  if (g->combo_announce_timer > 0.0f) {
    const float t = 1.7667f - g->combo_announce_timer;
    float a = (t < 0.1f) ? t / 0.1f : (t < 1.6667f ? 1.0f : (1.7667f - t) / 0.1f);
    if (a < 0.0f) a = 0.0f;
    if (a > 1.0f) a = 1.0f;
    const uint32_t tint = OTPV_RGBA(255, 255, 255, (uint32_t)(a * 255.0f));
    dtex_uv("game/combo/announce_bg_1p.png", 0.0f, 0.0f, 560.0f, 240.0f, 362.0f, 12.0f, 560.0f, 240.0f, tint);
    char buf[16];
    snprintf(buf, sizeof buf, "%d", g->combo_announce_val);
    const int n = (int)strlen(buf);
    const float scale = (n <= 3) ? 1.0f : (n == 4 ? 0.85f : 0.85f * 4.0f / (float)n);
    const float pitch = (n <= 3) ? 64.0f : (n == 4 ? 54.0f : 54.0f * 4.0f / (float)n);
    const float first = (n <= 3) ? (204.0f - 32.0f * (float)(n - 1))
                                 : (n == 4 ? 134.0f : 296.0f - 54.0f * 4.0f / (float)n * (float)(n - 1));
    const float text_x = (n <= 3) ? 392.0f : 398.0f;
    for (int i = 0; i < n; ++i) {
      const int d = buf[i] - '0';
      dtex_uv("game/combo/announce_digit_1p.png", 0.0f, (float)(d * 104), 104.0f, 104.0f,
              362.0f + first + pitch * (float)i - 52.0f * scale, 80.0f, 104.0f * scale, 104.0f,
              tint);
    }
    dtex_uv("game/combo/announce_text.png", 0.0f, 0.0f, 123.0f, 46.0f,
            362.0f + text_x - 84.0f * scale, 139.0f, 123.0f * scale, 46.0f, tint);
  }

  // Score
  dtex_r("game/lane/lane_score_cover.png", 0.0f, LANE_TOP_D + 12.0f, 304.0f, 52.0f);
  {
    const int score = g->score;
    char buf[16];
    snprintf(buf, sizeof buf, "%d", score < 0 ? 0 : score);
    const int n = (int)strlen(buf);
    GfxTexture* st = skin_get("game/lane/score_number.png");
    if (st) {
      const float stt = g->score_pop_timer > 0.0f ? 0.45f - g->score_pop_timer : 1.0f;
      const float grown = text_stretch(stt);
      for (int i = 0; i < n; ++i) {
        const int d = buf[i] - '0';
        const float lx = 255.0f - (float)n * 30.0f + (float)i * 30.0f;
        gfx_texture_draw_uv(st, (float)d * 56.0f, 0.0f, 56.0f, 64.0f, DSX(lx),
                            DSY(LANE_TOP_D + 5.5f - grown), DSW(56.0f), DSH(64.0f + grown), WHITE);
      }
      // ScoreAdditionView + ScoreAddition.anim: every score increase runs its own row (rows
      // overlap; 0.4467 s each). The digits are score_number's, tinted (0.996, 0.4, 0) orange,
      // right-aligned at x 255 above the score; horizontalOffset 30 -> 0 over the first .08 s,
      // verticalOffset -58.5 -> -61.5 -> -76.5; the row's CanvasGroup alpha ramps 0..1 in .05 s
      // and out over the last .08 s.
      static const float sa_a[4][2] = {{0.0f, 0.0f}, {0.05f, 1.0f}, {0.3667f, 1.0f}, {0.4467f, 0.0f}};
      static const float sa_x[2][2] = {{0.0f, 30.0f}, {0.08f, 0.0f}};
      static const float sa_y[4][2] = {{0.2794f, -58.5f}, {0.3454f, -61.5f}, {0.3667f, -61.5f}, {0.4467f, -76.5f}};
      for (int ai = 0; ai < 16; ++ai) {
        const double start = g->score_adds[ai].start_ms;
        const int pts = g->score_adds[ai].points;
        if (start <= -1e11 || pts <= 0) continue;
        const float t = (float)((g->song_ms - start) * 0.001);
        if (t < 0.0f || t >= 0.4467f) continue;
        const uint32_t alpha = (uint32_t)(anim_curve(sa_a, 4, t) * 255.0f);
        const float dx = anim_curve(sa_x, 2, t);
        const float dy = anim_curve(sa_y, 4, t);
        char pbuf[16];
        const int pn = snprintf(pbuf, sizeof pbuf, "%d", pts);
        for (int i = 0; i < pn; ++i) {
          const int d = pbuf[i] - '0';
          const float lx = 255.0f - (float)pn * 30.0f + (float)i * 30.0f + dx;
          gfx_texture_draw_uv(st, (float)d * 56.0f, 0.0f, 56.0f, 64.0f, DSX(lx),
                              DSY(LANE_TOP_D + 5.5f + dy), DSW(56.0f), DSH(64.0f),
                              OTPV_RGBA(254, 102, 0, alpha));
        }
      }
    }
  }

  // PlayScoreRankView.ShowScore: the score rank badge sits at (152,118) above the lane (208 px
  // ScoreRank prefab, anchor top-left of the NoteLane/ScoreCounter). On entering a new rank the
  // PlayScoreRank clip runs 2.6833 s: the badge drifts up 0..54.7 px over 2.6667 s, its alpha
  // rises over the first ~0.23 s and fades out by the end. The prefab's ScoreRankAnimation
  // shows the rank icon at its last frame, 5 px below the root's centre.
  if (g->play_rank >= 1 && g->play_rank <= 7) {
    const float pt = (float)((g->song_ms - g->play_rank_changed_ms) * 0.001);
    if (pt >= 0.0f && pt < 2.6834f) {
      const float pa = anim_curve(otpv_play_rank_alpha, OTPV_PLAY_RANK_ALPHA_N, pt);
      const float py = anim_curve(otpv_play_rank_y, OTPV_PLAY_RANK_Y_N, pt);
      char rp[64];
      snprintf(rp, sizeof rp, "game/rank_result_anim/s%d.png", 72 + 2 * g->play_rank);
      // The ScoreRankAnimation last frame is row 76 at ty 5 (5 px down) for the six normal
      // ranks and row 86 at ty 0 for Kiwami.
      const float last_dy = g->play_rank == 7 ? 0.0f : 5.0f;
      sel_tex(rp, 152.0f - 104.0f, LANE_TOP_D - 118.0f - py + last_dy - 104.0f, 208.0f, 208.0f,
              OTPV_RGBA(255, 255, 255, (uint32_t)(fminf(1.0f, fmaxf(0.0f, pa)) * 255.0f)));
    }
  }

  // Timing feedback over drum (player.rs: x=356, y=LANE_TOP-59, #379bff early / #ff4b41 late).
  if (!g->auto_play && g->judge_timer > 0.0f && g->last_judge > 0 && g->last_judge <= 2) {
    // TimingFeedbackView.cs: the offset text lives .45 s and fades over its last .12 s; the
    // offset's sign is kept even when it rounds to zero (TimingOffsetText.Format, round away
    // from zero); the colour is EarlyColor < 0, LateColor > 0, white at 0.
    const float talpha = fminf(1.0f, fmaxf(0.0f, g->judge_timer / 0.12f));
    const double off = g->last_offset_ms;
    const int mag = (int)(fabs(off) + 0.5);
    char tbuf[24];
    snprintf(tbuf, sizeof tbuf, "%s%dms", off < 0.0 ? "-" : "+", mag);
    const uint32_t col = off < 0.0 ? OTPV_RGB(55, 155, 255)
                       : off > 0.0 ? OTPV_RGB(255, 75, 65) : OTPV_RGB(255, 255, 255);
    sel_text_c(396.0f, LANE_TOP_D - 42.0f, 38.0f,
               (col & 0x00FFFFFFu) | ((uint32_t)(talpha * 255.0f) << 24), 1, GFX_FONT_UI, tbuf);
  }

  // Balloon swelling / pop bubble over judge (BalloonCounterView.cs). Unpopped: the body frame is
  // InflationFrames[min(5, hits*6/total)]; popped: frame 7 fading over PopFadeSeconds (166 ms).
  // An unpopped balloon and its counter vanish the moment its EndTime passes (is_balloon_active
  // is cleared by the long-note expiry above); only a popped one fades.
  if ((g->is_balloon_active || g->balloon_pop_timer > 0.0f) && g->has_chart) {
    const float alpha = g->is_balloon_active ? 1.0f : fmaxf(0.0f, g->balloon_pop_timer / 0.166f);
    const uint32_t tint = OTPV_RGBA(255, 255, 255, (uint32_t)(alpha * 255.0f));
    int frame = 7;
    if (g->is_balloon_active) {
      static const int map[6] = {0, 2, 3, 4, 5, 6};
      const int rem = g->active_balloon_rem > 0 ? g->active_balloon_rem : 0;
      const int total = g->active_balloon_total;
      const int hits = total - rem;
      int stage = (total > 0 && hits > 0) ? (hits * 6 / total) : 0;
      if (stage > 5) stage = 5;
      frame = map[stage];
    }
    dtex_uv("game/balloon/pop.png", (float)(frame % 3) * 384.0f, (float)(frame / 3) * 360.0f,
            384.0f, 360.0f, 645.0f, LANE_TOP_D - 81.0f, 384.0f, 360.0f, tint);
    sel_tex("game/balloon/bubble.png", 589.0f, LANE_TOP_D - 253.0f, 280.0f, 256.0f, tint);
    char bbuf[16];
    const int bn = snprintf(bbuf, sizeof bbuf, "%d", g->is_balloon_active ? g->active_balloon_rem : 0);
    GfxTexture* dt = skin_get("game/drumroll_counter/counter.png");
    if (dt) {
      const float grown = text_stretch(fmaxf(0.0f, 0.65f - g->balloon_timer));
      for (int i = 0; i < bn; ++i) {
        const int d = bbuf[i] - '0';
        const float lx = 723.0f - (float)bn * 32.0f + (float)i * 64.0f;
        gfx_texture_draw_uv(dt, (float)d * 96.0f, 0.0f, 96.0f, 112.0f, DSX(lx),
                            DSY(LANE_TOP_D - 180.0f - grown), DSW(77.0f), DSH(90.0f + grown), tint);
      }
    }
  } else if (g->roll_counter_timer > 0.0f) {
    // DrumrollCounterView + DrumrollCounter.anim: alpha holds 1 until 2.532 s and fades over
    // the last 166 ms; the digits stretch via TextStretch.anim from the last hit.
    const float re = 2.698f - g->roll_counter_timer;
    const float ra = re < 2.532f ? 1.0f : fmaxf(0.0f, (2.698f - re) / 0.166f);
    if (ra > 0.0f) {
      const uint32_t rtint = OTPV_RGBA(255, 255, 255, (uint32_t)(ra * 255.0f));
      dtex_r("game/drumroll_counter/bubble.png", 296.0f, LANE_TOP_D - 271.0f, 464.0f, 272.0f);
      char buf[16];
      snprintf(buf, sizeof buf, "%d", g->roll_counter);
      const int n = (int)strlen(buf);
      GfxTexture* dt = skin_get("game/drumroll_counter/counter.png");
      if (dt) {
        const float grown = text_stretch(re);
        for (int i = 0; i < n; ++i) {
          const int d = buf[i] - '0';
          const float lx = 520.0f - (float)n * 40.0f + (float)i * 80.0f;
          gfx_texture_draw_uv(dt, (float)d * 96.0f, 0.0f, 96.0f, 112.0f, DSX(lx),
                              DSY(LANE_TOP_D - 215.0f - grown), DSW(96.0f), DSH(112.0f + grown),
                              rtint);
        }
      }
    }
  }

  // Soul gauge
  draw_soul_gauge(g, LANE_TOP_D);
  draw_flights(g);
  draw_kusudama(g);
  player_tag(0,448);

  // SongTransition opening half (frames 60..109, 532 ms) over the play scene.
  if (g->intro_curtain) {
    const float t = g->intro_curtain_t;
    const float f = 60.0f + (109.0f - 60.0f) * (t / 0.532f);
    const float info = fmaxf(0.0f, fminf(1.0f, 1.0f - t / 0.133f));
    draw_song_transition(g, f, info, 1);
  }

  if (g->ending_active) draw_ending(g);

  // Pause overlay
  if (g->paused) draw_pause_drawer(g);
}

// ---------------------------------------------------------------- Result
// Geometry from OurTaikoPlay's Result.Enso scene (Stage/ScorePage + FadeIn/Background), design px:
// Board (40,180) 903x847; Success/footer_1p (76,176) 1796x896; Fuji (583,280) 1336x800;
// score digits 8 x 64x82 from x=392 down to 70 at y=322 (cells 0..9 outline, 10..19 fill);
// judge labels from max_combo_ja.png; judge_num cells 36x48 at x=842..718, rows y=290..538;
// crown (308,425) 168x168 with shine (232,349) 320x320; message (410,626) 520x340.

static void res_digit_cell(const char* sheet, const char* rel, float cell_x, float cell_w,
                           float cell_h, float x, float y, float w, float h) {
  (void)sheet;
  dtex_uv(rel, cell_x, 0.0f, cell_w, cell_h, x, y, w, h, WHITE);
}

static void draw_result_soul_gauge(const OtpvGame* g, int shown_cells) {
  const int clear_cell = clear_cells(g);
  const float scale = 0.7f;
  const float shift = (float)(clear_cell - 30) * 21.0f;
  const float shift_r = shift * scale;
  const float gx = 74.0f, gy = 209.0f;

  GfxTexture* empty = skin_get("game/gauge/1p_unfilled.png");
  const float pieces[][3] = {
      {0.0f, 18.0f, 18.0f}, {20.0f, 24.0f, 597.0f + shift}, {26.0f, 55.0f, 29.0f},
      {57.0f, 61.0f, 418.0f - shift}, {63.0f, 65.0f, 2.0f}, {67.0f, 71.0f, 136.0f}};
  if (empty) {
    float x = gx;
    const float eh = (float)gfx_texture_height(empty);
    for (int i = 0; i < 6; ++i) {
      const float from = pieces[i][0], to = pieces[i][1], w = pieces[i][2] * scale;
      gfx_texture_draw_uv(empty, from, 0.0f, to - from, eh, DSX(x), DSY(gy), DSW(w),
                          DSH(eh * scale), WHITE);
      x += w;
    }
  }

  const int solid = shown_cells < 0 ? 0 : (shown_cells > 50 ? 50 : shown_cells);
  const int is_clear = solid >= clear_cell;
  const float bar_x = 87.0f;
  const float cell_w = 21.0f * scale;  // 14.7 px
  for (int cell = 0; cell < solid && cell < clear_cell - 1; ++cell) {
    dtex_r("game/gauge/1p_bar.png", bar_x + (float)cell * cell_w, 240.0f, cell_w, 23.1f);
  }
  if (is_clear) {
    dtex_r("game/gauge/bar_clear_transition.png", bar_x + (float)(clear_cell - 1) * cell_w,
           215.0f, 16.8f, 50.4f);
  }
  for (int cell = clear_cell; cell < solid; ++cell) {
    const float cx = bar_x + (float)cell * cell_w;
    dtex_r("game/gauge/bar_clear_top.png", cx, 217.0f, cell_w, 23.8f);
    dtex_r("game/gauge/bar_clear_bottom.png", cx, 241.0f, cell_w, 22.4f);
  }

  if (solid == 50) {
    const char* rainbow = clear_cell == 30 ? "result/gauge/rainbow_easy.png" :
                          clear_cell == 35 ? "result/gauge/rainbow_normal.png" : "result/gauge/rainbow_hard.png";
    const float phase = (float)g->end_timer / 0.075f;
    const int frame = (int)phase % 8;
    for (int layer = 0; layer < 2; ++layer) {
      const float a = layer ? (phase - floorf(phase)) : 1.0f;
      dtex_uv(rainbow, 0.0f, 78.0f * ((frame + layer) % 8), 1057.0f, 78.0f, 82.0f, 212.0f,
              739.9f, 54.6f, OTPV_RGBA(255, 255, 255, (int)(a * 255.0f)));
    }
  }

  GfxTexture* tick = skin_get("game/gauge/tick.png");
  if (tick) {
    const float tw = (float)gfx_texture_width(tick), th = (float)gfx_texture_height(tick);
    for (int cell = 0; cell <= 50; ++cell) {
      const float cut = (cell >= clear_cell) ? 0.0f : 33.0f;
      gfx_texture_draw_uv(tick, 0.0f, cut, tw, th - cut,
                          DSX(gx + (12.0f + (float)cell * 21.0f) * scale),
                          DSY(gy + (12.0f + cut) * scale), DSW(tw * scale),
                          DSH((th - cut) * scale), OTPV_RGBA(255, 255, 255, 173));
    }
  }

  // Result.Enso.unity Clear label sits at x=663 for Oni (clear_cell=40).
  dtex_r(is_clear ? "result/gauge/clear_ja.png" : "result/gauge/clear_dark_ja.png",
         663.0f + (float)(clear_cell - 40) * cell_w, 210.0f, 84.0f, 28.0f);
  if (solid == 50) {
    char fire[64];
    const int flame = (int)(fmax(0.0, g->end_timer) / 0.05) % 8;
    snprintf(fire, sizeof fire, "result/gauge/tamashii_fire/%d.png", flame);
    dtex_r(fire, 794.0f, 118.0f, 179.2f, 179.2f);
  }
  dtex_r(is_clear ? "game/gauge/tamashii.png" : "game/gauge/tamashii_dark.png",
         823.0f, 207.0f, 61.6f, 61.6f);
  (void)shift_r;
}

// SongTransition.cs / loading_song.txt: the Nijiiro rainbow curtain.
// f = loading_song frame (5..109), info = title/band alpha, second = opening half over play.
static float st_poly(float f, const float* keys, int count) {
  // keys: frame, value pairs
  if (count <= 0) return 0.0f;
  if (f <= keys[0]) return keys[1];
  for (int i = 1; i < count; ++i) {
    const float f0 = keys[(i - 1) * 2], v0 = keys[(i - 1) * 2 + 1];
    const float f1 = keys[i * 2], v1 = keys[i * 2 + 1];
    if (f <= f1) return v0 + (v1 - v0) * (f - f0) / (f1 - f0);
  }
  return keys[(count - 1) * 2 + 1];
}

static void st_don_at(float f, float* x, float* y, float* alpha) {
  static const float k[][4] = {
      {0, 160.0f, 294.0f, 0.0f},     {34, 160.0f, 294.0f, 0.0f},
      {35, -166.25f, 738.1f, 0.0f},  {37, -138.9f, 708.4f, 0.1016f},
      {40, -89.75f, 672.95f, 0.25f}, {45, 9.6f, 658.45f, 0.5f},
      {50, 99.95f, 704.85f, 0.75f},  {55, 160.0f, 786.0f, 1.0f},
      {60, 160.0f, 786.0f, 1.0f},    {65, 160.0f, 806.0f, 1.0f},
      {66, 160.0f, 786.4f, 0.9609f}, {70, 160.0f, 681.9f, 0.7578f},
      {75, 160.0f, 492.55f, 0.3867f},{79, 160.0f, 294.0f, 0.0f},
      {109, 160.0f, 294.0f, 0.0f},
  };
  const int n = (int)(sizeof(k) / sizeof(k[0]));
  if (f <= k[0][0]) { *x = k[0][1]; *y = k[0][2]; *alpha = k[0][3]; return; }
  for (int i = 1; i < n; ++i) {
    if (f <= k[i][0]) {
      const float u = (f - k[i - 1][0]) / (k[i][0] - k[i - 1][0]);
      *x = k[i - 1][1] + (k[i][1] - k[i - 1][1]) * u;
      *y = k[i - 1][2] + (k[i][2] - k[i - 1][2]) * u;
      *alpha = k[i - 1][3] + (k[i][3] - k[i - 1][3]) * u;
      return;
    }
  }
  *x = k[n - 1][1]; *y = k[n - 1][2]; *alpha = k[n - 1][3];
}

static void draw_song_transition(const OtpvGame* g, float f, float info, int second) {
  (void)g;
  const char* base = "global/rainbow_transition/";
  char path[96];
  const int full = (f >= 35.0f && f <= 78.0f);
  if (full) {
    snprintf(path, sizeof path, "%srainbow_bg.png", base);
    dtex_r(path, 0.0f, 0.0f, 1920.0f, 1080.0f);
  } else {
    // CurtainLeft (#47@0) and CurtainRight (#49@1), 960*scale x 1080 centred at tx,540.
    for (int side = 0; side < 2; ++side) {
      float tx, sx;
      if (f <= 5.0f) { tx = side ? 2160.0f : -240.0f; sx = 0.5f; }
      else if (f < 34.0f) {
        const float u = (f - 5.0f) / 29.0f;
        tx = side ? 2160.0f - 720.0f * u : -240.0f + 720.0f * u;
        sx = 0.5f + 0.5f * u;
      } else if (f <= 79.0f) { tx = side ? 1440.0f : 480.0f; sx = 1.0f; }
      else {
        const float u = fminf(1.0f, (f - 79.0f) / 30.0f);
        tx = side ? 1440.0f + 720.0f * u : 480.0f - 720.0f * u;
        sx = 1.0f - 0.5f * u;
      }
      const float w = 960.0f * sx;
      snprintf(path, sizeof path, "%srainbow_bg_top.png", base);
      dtex_r(path, tx - w * 0.5f, 0.0f, w, 1080.0f);
    }
  }

  // Additive RainbowGlow along the bottom (#55@3 alpha), at Glow (960,-824) 1920x512.
  static const float glow_k[] = {35, 0.0f, 36, 0.0156f, 54, 0.2852f, 55, 0.3008f,
                                 60, 0.3008f, 61, 0.2656f, 68, 0.0352f, 69, 0.0f};
  const float ga = st_poly(f, glow_k, 8);
  if (ga > 0.002f) {
    gfx_set_blend(GFX_BLEND_ADD);
    dtex_uv("global/rainbow_transition/rainbow_bg_bottom.png", 0.0f, 144.0f, 800.0f, 256.0f,
            0.0f, 568.0f, 1920.0f, 512.0f, OTPV_RGBA(255, 255, 255, (uint32_t)(ga * 255.0f)));
    gfx_set_blend(GFX_BLEND_ALPHA);
  }

  // Eleven RainbowStar sprites (#3@4 alpha), 128*scale at the scene's screen placements.
  static const float star_k[] = {45, 0.0f, 55, 1.0f, 60, 1.0f, 69, 0.0f};
  const float sa = st_poly(f, star_k, 4);
  if (sa > 0.002f) {
    static const float stars[11][3] = {
        {209.75f, 542.55f, 0.59998f}, {92.35f, 283.00f, 0.47829f},
        {154.20f, 330.75f, 0.26784f}, {292.35f, 246.35f, 0.44998f},
        {1259.00f, 201.85f, 0.78998f}, {1845.70f, 228.45f, 0.37422f},
        {1791.70f, 268.40f, 0.24998f}, {1388.50f, 664.80f, 0.44713f},
        {1821.20f, 423.20f, 0.56000f}, {1472.00f, 607.70f, 0.25038f},
        {552.60f, 628.95f, 0.74998f}};
    for (int i = 0; i < 11; ++i) {
      const float side = 128.0f * stars[i][2];
      dtex_uv("global/rainbow_transition/rainbow_bg_bottom.png", 0.0f, 416.0f, 64.0f, 64.0f,
              stars[i][0] - side * 0.5f, stars[i][1] - side * 0.5f, side, side,
              OTPV_RGBA(255, 255, 255, (uint32_t)(sa * 255.0f)));
    }
  }

  // Don / Katsu (loading_song tracks), 560x560 around (tx,ty); katsu mirrors x around 960.
  float dx, dy, da;
  st_don_at(f, &dx, &dy, &da);
  if (da > 0.002f) {
    const uint32_t tint = OTPV_RGBA(255, 255, 255, (uint32_t)(da * 255.0f));
    dtex_uv("global/rainbow_transition/chara_left.png", 0.0f, 0.0f, 280.0f, 280.0f,
            dx - 280.0f, dy - 280.0f, 560.0f, 560.0f, tint);
    dtex_uv("global/rainbow_transition/chara_right.png", 0.0f, 0.0f, 280.0f, 280.0f,
            (1920.0f - dx) - 280.0f, dy - 280.0f, 560.0f, 560.0f, tint);
  }

  // Title band: RainbowBand 1600x256, centred (960,400), alpha = info.
  const float bw = 1600.0f * (second ? 1.5f - 0.5f * info : 0.25f + 0.75f * info);
  const float bh = 256.0f * (second ? 0.1f + 0.9f * info : 1.0f);
  if (info > 0.002f) {
    dtex_uv("global/rainbow_transition/rainbow_bg_bottom.png", 0.0f, 0.0f, 800.0f, 128.0f,
            960.0f - bw * 0.5f, 400.0f - bh * 0.5f, bw, bh,
            OTPV_RGBA(255, 255, 255, (uint32_t)(info * 255.0f)));
    // Hint strip (chara_center.png) at Hint (960,-824) 1920x512, alpha = info.
    dtex_uv("global/rainbow_transition/chara_center.png", 0.0f, 0.0f, 960.0f, 256.0f,
            0.0f, 568.0f, 1920.0f, 512.0f, OTPV_RGBA(255, 255, 255, (uint32_t)(info * 255.0f)));
  }

  // Title / subtitle (Title 960,-382 1920x102.4; Subtitle 960,-462 1920x64).
  if (g->song_count > 0) {
    const OtpvSongEntry* s = &g->songs[g->sel_song];
    const uint32_t ta = (uint32_t)(info * 255.0f);
    sel_text_fit(960.0f, 382.0f, 80.0f, 1800.0f, OTPV_RGBA(255, 255, 255, ta), 1, GFX_FONT_TITLE,
                 s->title);
    sel_text_fit(960.0f, 462.0f, 52.0f, 1700.0f, OTPV_RGBA(255, 255, 255, ta), 1, GFX_FONT_UI,
                 visible_subtitle(s->subtitle));
  }
}

static void render_loading(const OtpvGame* g) {
  // The closing half runs over the song-select screen (frames 5..55); frame 55 is parked while loading.
  render_select(g);
  const float t = g->loading_timer;
  float f = 55.0f;
  float info = 1.0f;
  if (t < 0.532f) {
    f = 5.0f + (55.0f - 5.0f) * (t / 0.532f);
    info = fmaxf(0.0f, fminf(1.0f, (t - 0.266f) / 0.266f));
  }
  draw_song_transition(g, f, info, 0);
}

static void draw_result_timing_page(const OtpvGame* g, float ox, float alpha) {
  if (alpha <= 0.01f) return;
  const uint32_t wht = OTPV_RGBA(255, 255, 255, (uint32_t)(alpha * 255.0f));
  const uint32_t ink = OTPV_RGBA(40, 32, 28, (uint32_t)(alpha * 255.0f));
  const uint32_t sub = OTPV_RGBA(110, 96, 86, (uint32_t)(alpha * 255.0f));
  // Matches ScorePage board footprint (40, 180) 903x847 using result/analysis_rounded.png.
  const float bx = 40.0f + ox, by = 180.0f, bw = 903.0f, bh = 847.0f;
  gfx_round_rect(DSX(bx - 4.0f), DSY(by - 4.0f), DSW(bw + 8.0f), DSH(bh + 8.0f), DSW(32.0f),
                 OTPV_RGBA(30, 22, 26, (uint32_t)(alpha * 255.0f)));
  gfx_round_rect(DSX(bx + 6.0f), DSY(by + 6.0f), DSW(bw - 12.0f), DSH(bh - 12.0f), DSW(26.0f),
                 OTPV_RGBA(250, 246, 238, (uint32_t)(alpha * 255.0f)));
  sel_nineslice("result/analysis_rounded.png", bx + 20.0f, by + 18.0f, bw - 40.0f, 70.0f, 16.0f, 64.0f, 64.0f);
  gfx_round_rect(DSX(bx + 22.0f), DSY(by + 20.0f), DSW(bw - 44.0f), DSH(66.0f), DSW(18.0f),
                 OTPV_RGBA(232, 86, 46, (uint32_t)(alpha * 255.0f)));
  sel_text_fit(bx + bw * 0.5f, by + 53.0f, 40.0f, 600.0f, wht, 1, GFX_FONT_TITLE, "判定详情");

  // Compute statistics from recorded manual hits.
  const int n = g->auto_play ? 0 : g->hit_offset_count;
  double mean = 0.0, var = 0.0, abs_sum = 0.0;
  if (n > 0) {
    for (int i = 0; i < n; ++i) {
      mean += g->hit_offsets[i];
      abs_sum += fabs((double)g->hit_offsets[i]);
    }
    mean /= n;
    for (int i = 0; i < n; ++i) {
      const double d = g->hit_offsets[i] - mean;
      var += d * d;
    }
    var = sqrt(var / n);
    abs_sum /= n;
  }

  // 3 metric boxes (Result.Enso.unity TimingPage MetricCaption0..2 / MetricValue0..2)
  static const char* const mcap[3] = {"平均偏移", "标准差", "绝对平均"};
  char mval[3][32];
  if (n > 0) {
    snprintf(mval[0], sizeof mval[0], "%+.1f ms", mean);
    snprintf(mval[1], sizeof mval[1], "%.1f ms", var);
    snprintf(mval[2], sizeof mval[2], "%.1f ms", abs_sum);
  } else {
    snprintf(mval[0], sizeof mval[0], "—");
    snprintf(mval[1], sizeof mval[1], "—");
    snprintf(mval[2], sizeof mval[2], "—");
  }
  for (int i = 0; i < 3; ++i) {
    const float mx = bx + 28.0f + (float)i * 288.0f, my = by + 108.0f;
    gfx_round_rect(DSX(mx), DSY(my), DSW(270.0f), DSH(118.0f), DSW(16.0f),
                   OTPV_RGBA(232, 224, 210, (uint32_t)(alpha * 255.0f)));
    sel_text_c(mx + 135.0f, my + 30.0f, 26.0f, sub, 0, GFX_FONT_UI, mcap[i]);
    sel_text_fit(mx + 135.0f, my + 78.0f, 40.0f, 240.0f, ink, 0, GFX_FONT_TITLE, mval[i]);
  }

  // Timing offset histogram (-110..+110 ms, 45 bins)
  const float hx = bx + 68.0f, hy = by + 288.0f, hw = 770.0f, hh = 290.0f;
  gfx_round_rect(DSX(hx), DSY(hy), DSW(hw), DSH(hh), DSW(12.0f),
                 OTPV_RGBA(34, 30, 38, (uint32_t)(alpha * 235.0f)));
  // Good (±25ms) / Ok (±75ms) / Bad (±108ms) window bands
  const float px_per_ms = hw / 220.0f;
  const float cx = hx + hw * 0.5f;
  gfx_rect(DSX(cx - 75.0f * px_per_ms), DSY(hy + 8.0f), DSW(150.0f * px_per_ms), DSH(hh - 16.0f),
           OTPV_RGBA(235, 190, 60, (uint32_t)(alpha * 42.0f)));
  gfx_rect(DSX(cx - 25.0f * px_per_ms), DSY(hy + 8.0f), DSW(50.0f * px_per_ms), DSH(hh - 16.0f),
           OTPV_RGBA(80, 215, 120, (uint32_t)(alpha * 60.0f)));
  gfx_rect(DSX(cx - 1.0f), DSY(hy + 8.0f), DSW(2.0f), DSH(hh - 16.0f),
           OTPV_RGBA(255, 255, 255, (uint32_t)(alpha * 140.0f)));

  sel_text_c(hx + 95.0f, hy - 22.0f, 24.0f, OTPV_RGBA(55, 140, 235, (uint32_t)(alpha * 255.0f)), 0, GFX_FONT_UI, "← 偏早 (Early)");
  sel_text_c(hx + hw - 95.0f, hy - 22.0f, 24.0f, OTPV_RGBA(230, 75, 60, (uint32_t)(alpha * 255.0f)), 0, GFX_FONT_UI, "偏晚 (Late) →");

  if (n > 0) {
    int bins[45] = {0}, max_bin = 1;
    for (int i = 0; i < n; ++i) {
      int b = (int)((g->hit_offsets[i] + 110.0f) / 220.0f * 45.0f);
      if (b < 0) b = 0;
      if (b > 44) b = 44;
      if (++bins[b] > max_bin) max_bin = bins[b];
    }
    const float bw_col = (hw - 16.0f) / 45.0f;
    for (int b = 0; b < 45; ++b) {
      if (!bins[b]) continue;
      const float frac = (float)bins[b] / (float)max_bin;
      const float bh_col = frac * (hh - 32.0f);
      const float ms_mid = -110.0f + (b + 0.5f) * (220.0f / 45.0f);
      const uint32_t bc = fabsf(ms_mid) <= 25.0f ? OTPV_RGBA(255, 195, 55, (uint32_t)(alpha * 255.0f))
                        : fabsf(ms_mid) <= 75.0f ? OTPV_RGBA(95, 200, 255, (uint32_t)(alpha * 255.0f))
                                                 : OTPV_RGBA(255, 95, 80, (uint32_t)(alpha * 255.0f));
      gfx_rect(DSX(hx + 8.0f + b * bw_col + 1.0f), DSY(hy + hh - 12.0f - bh_col),
               DSW(fmaxf(2.0f, bw_col - 2.0f)), DSH(bh_col), bc);
    }
    const float mx = cx + (float)fmax(-108.0, fmin(108.0, mean)) * px_per_ms;
    gfx_rect(DSX(mx - 2.0f), DSY(hy + 8.0f), DSW(4.0f), DSH(hh - 16.0f),
             OTPV_RGBA(255, 255, 255, (uint32_t)(alpha * 240.0f)));
  } else {
    sel_text_c(hx + hw * 0.5f, hy + hh * 0.5f, 32.0f,
               OTPV_RGBA(230, 224, 218, (uint32_t)(alpha * 255.0f)), 0, GFX_FONT_UI,
               g->auto_play ? "自动演奏模式无判定偏移数据" : "暂无有效击打记录");
  }

  // Axis ticks
  static const int ticks[5] = {-100, -50, 0, 50, 100};
  for (int i = 0; i < 5; ++i) {
    char tb[16];
    snprintf(tb, sizeof tb, "%+dms", ticks[i]);
    if (ticks[i] == 0) snprintf(tb, sizeof tb, "0ms");
    sel_text_c(cx + ticks[i] * px_per_ms, hy + hh + 24.0f, 22.0f, sub, 0, GFX_FONT_UI, tb);
  }

  // Counts & Early/Late footer summary
  char line1[128], line2[128];
  snprintf(line1, sizeof line1, "良 %d    可 %d    不可 %d    连打 %d    最大连击 %d",
           g->good, g->ok, g->bad, g->rolls, g->max_combo);
  snprintf(line2, sizeof line2, "偏早 %d    准确 %d    偏晚 %d",
           g->res_early, g->res_exact, g->res_late);
  sel_text_fit(bx + bw * 0.5f, by + 668.0f, 30.0f, bw - 80.0f, ink, 0, GFX_FONT_UI, line1);
  sel_text_fit(bx + bw * 0.5f, by + 728.0f, 28.0f, bw - 80.0f, sub, 0, GFX_FONT_UI, line2);
  sel_text_c(bx + bw * 0.5f, by + 774.0f, 24.0f, sub, 0, GFX_FONT_UI, "← / →  或  L / R 切换成绩与判定详情");
}

// ResultBoard.cs samples the Lumen timelines with frame = first + ms*0.06 (the cabinet's 60 fps
// container clock) and linear interpolation between rows; values clamp outside the clip.
static float lumen_sample(const OtpvLumen* c, float f, float def) {
  (void)def;
  if (!c || !c->keys || c->n <= 0) return 1.0f;
  if (f <= c->first) return c->keys[1];
  const int lasti = (c->n - 1) * 2;
  if (f >= c->last) return c->keys[lasti + 1];
  int i = 0;
  while (2 * i + 2 < lasti && c->keys[2 * i + 2] <= f) i += 1;
  const float f0 = c->keys[2 * i], v0 = c->keys[2 * i + 1];
  const float f1 = c->keys[2 * i + 2], v1 = c->keys[2 * i + 3];
  return f1 > f0 ? v0 + (v1 - v0) * (f - f0) / (f1 - f0) : v0;
}

// A number's landing pop: its scale from the clip's first frame at the landing moment; 1 once
// the clip has run out (ResultBoard.Pop).
static float lumen_pop(const OtpvLumen* c, float land_sec, float now_sec) {
  const float f = c->first + (now_sec - land_sec) * 1000.0f * 0.06f;
  return f > c->last ? 1.0f : lumen_sample(c, f, 1.0f);
}

// One sprite as a rotated quad about its pivot: (px, py) is the pivot point in design pixels
// (y down); w/h is the drawn size; (pu, pv) is the pivot's fraction from the left / top; rot_deg
// is Unity's localEulerAngles.z (positive = counter-clockwise on screen).
static void draw_rot_sprite(const char* rel, float px, float py, float w, float h, float pu,
                            float pv, float rot_deg, uint32_t tint, int additive) {
  GfxTexture* tex = skin_get(rel);
  if (!tex || w <= 0.0f || h <= 0.0f) return;
  const float tw = (float)gfx_texture_width(tex), th = (float)gfx_texture_height(tex);
  const float a = rot_deg * 0.0174532924f;
  const float cs = cosf(a), sn = sinf(a);
  static const float uu[4] = {0.0f, 1.0f, 1.0f, 0.0f};
  static const float vv[4] = {0.0f, 0.0f, 1.0f, 1.0f};
  float xy[8], uv[8];
  for (int k = 0; k < 4; ++k) {
    const float lx = (uu[k] - pu) * w;   // right
    const float ly = (pv - vv[k]) * h;   // up
    const float rx = lx * cs - ly * sn;
    const float ry = lx * sn + ly * cs;
    xy[2 * k] = DSX(px + rx);
    xy[2 * k + 1] = DSY(py - ry);
    uv[2 * k] = uu[k] * tw;
    uv[2 * k + 1] = vv[k] * th;
  }
  if (additive) gfx_set_blend(GFX_BLEND_ADD);
  gfx_texture_draw_quad(tex, xy, uv, tint);
  if (additive) gfx_set_blend(GFX_BLEND_ALPHA);
}

// ResultBoard.DrawCrown's sibling: ScoreRankAnimation.Show(rank, seconds) -- the score rank's
// entrance, frame = min(119, floor(seconds*60)) of rank_result.txt (rank_result_kiwami.txt for
// Kiwami). Layer rows are drawn from the root (181.1, 500.7) in design pixels; a row with any of
// the seven rank-icon shapes draws this rank's icon (s74..s86), 36/46 draw s36/s46; pivot, size,
// anchored position, scale and rotation (-rot) all come from the table. Kiwami shifts +17,-5.
static void draw_rank_anim(const OtpvGame* g, float score_ox, float rank_time, float rt) {
  const int rank = g->res_rank;
  if (rank < 1 || rank > 7 || rt < rank_time) return;
  const OtpvRankAnim* anim = &otpv_rank_anims[rank == 7 ? 1 : 0];
  int fi = (int)((rt - rank_time) * 60.0f);
  if (fi < 0) fi = 0;
  if (fi >= anim->nframes) fi = anim->nframes - 1;
  const OtpvRankFrame* fr = &anim->frames[fi];
  static const int rank_shapes[7] = {74, 76, 78, 80, 82, 84, 86};
  const int rank_shape = 72 + 2 * rank;  // 74 (White) .. 86 (Kiwami)
  const float rcx = 181.1f + score_ox, rcy = 500.7f;
  const float shift_x = rank == 7 ? 17.0f : 0.0f;
  const float shift_y = rank == 7 ? 5.0f : 0.0f;
  for (int i = 0; i < fr->count; ++i) {
    const OtpvRankRow* row = &fr->rows[i];
    if (row->alpha <= 0.004f) continue;
    int icon = 0;
    for (int s = 0; s < 7; ++s) if (rank_shapes[s] == row->shape) { icon = 1; break; }
    const int lookup = icon ? rank_shape : row->shape;
    char rel[80];
    if (icon) snprintf(rel, sizeof rel, "game/rank_result_anim/s%d.png", rank_shape);
    else if (row->shape == 36) snprintf(rel, sizeof rel, "game/rank_result_anim/s36.png");
    else if (row->shape == 46) snprintf(rel, sizeof rel, "game/rank_result_anim/s46.png");
    else continue;
    const OtpvRankShape* sh = NULL;
    for (int s = 0; s < anim->nshapes; ++s)
      if (anim->shapes[s].id == lookup) { sh = &anim->shapes[s]; break; }
    if (!sh) continue;
    const float w = sh->w * row->sx, h = sh->h * row->sy;
    const float pu = sh->w > 0.0f ? sh->ox / sh->w : 0.5f;
    const float pv = sh->h > 0.0f ? sh->oy / sh->h : 0.5f;
    draw_rot_sprite(rel, rcx + row->tx + shift_x, rcy + row->ty + shift_y, w, h, pu, pv,
                    -row->rot, OTPV_RGBA(255, 255, 255, (uint32_t)(row->alpha * 255.0f)),
                    row->blend == 8);
  }
}

static void render_result(const OtpvGame* g) {
  const int clear = g->res_clear;

  // Background: Sky0 and horizontally mirrored Sky1 (Result.Enso.unity SkyClear0/1).
  const char* skypath = clear ? "result/background/bg_sky_clear.png" : "result/background/background_1p.png";
  sel_flip(skypath, 0.0f, 0.0f, 960.0f, 1080.0f, 0, WHITE);
  sel_flip(skypath, 960.0f, 0.0f, 960.0f, 1080.0f, 1, WHITE);

  // result_bg_fuji.txt: clear Mt. Fuji squash-and-stretch entrance (0..89 frames @ 60 fps).
  const float bg_frame = fmodf(200.0f + (float)g->end_timer * 60.0f, 720.0f);
  float fuji_y = 280.0f, fuji_sy = 1.0f;
  if (clear) {
    static const float ft[7][2] = {{0, 280}, {22, 442}, {35, 120}, {50, 40}, {60, 361}, {74, 200}, {89, 280}};
    static const float fs[7][2] = {{0, 1.0f}, {22, 0.8f}, {35, 1.2f}, {50, 1.3f}, {60, 0.9f}, {74, 1.1f}, {89, 1.0f}};
    const float ff = (float)g->end_timer * 60.0f;
    if (ff < 89.0f) {
      fuji_y = anim_curve(ft, 7, ff);
      fuji_sy = anim_curve(fs, 7, ff);
    }
  }
  dtex_r(clear ? "result/background/bg_fuji_clear.png" : "result/background/bg_fuji.png",
         583.0f, fuji_y, 1336.0f, 800.0f * fuji_sy);
  draw_result_clouds(bg_frame, clear);
  dtex_r("result/background/bg_header.png", 0.0f, 0.0f, 1920.0f, 176.0f);
  if (clear) {
    dtex_r("result/background/footer_1p.png",76,176,1796,896);
  }

  if (g->song_count > 0) {
    const OtpvSongEntry* s = &g->songs[g->sel_song];
    sel_text_fit(960,86,58,1400,WHITE,1,GFX_FONT_TITLE,s->title);
  }

  // Page slide transition (ResultAnalysisView: CubicOut 0.16s, ±65 px)
  const float raw_t = fminf(1.0f, fmaxf(0.0f, g->res_page_t));
  const float ease = 1.0f - (1.0f - raw_t) * (1.0f - raw_t) * (1.0f - raw_t);
  const float score_a = g->res_page == 0 ? ease : (1.0f - ease);
  const float detail_a = g->res_page == 1 ? ease : (1.0f - ease);
  const float score_ox = g->res_page == 0 ? -65.0f * (1.0f - ease) : -65.0f * ease;
  const float detail_ox = g->res_page == 1 ? 65.0f * (1.0f - ease) : 65.0f * ease;

  // ResultSequence.cs timings (script frames at 120 fps):
  // fade 100+316.67 ms, wait gauge 100f, 7f/cell, wait score 100f, rows every 50f,
  // score 100f after row 4, rank 2 s, crown 500f, action 150f.
  const float rt = (float)g->end_timer;
  const float FADE_END = 0.4166667f, WAIT_GAUGE = 0.8333333f, CELL = 0.0583333f;
  const float WAIT_SCORE = 0.8333333f, ROW = 0.4166667f, SCORE_MS = 0.8333333f;
  // ResultSequence.cs (upstream): RankDurationMs = 77.5 * (1000/60) = 1.2916667 s.
  const float SCORE_TO_CROWN = 4.1666667f, RANK_DUR = 1.2916667f, CROWN_TO_ACTION = 1.25f;
  int target_cells = (int)floorf((float)(g->gauge / 200.0));
  if (target_cells < 0) target_cells = 0;
  if (target_cells > 50) target_cells = 50;
  const float gauge_start = FADE_END + WAIT_GAUGE;
  int gauge_cells = rt > gauge_start ? (int)floorf((rt - gauge_start) / CELL) : 0;
  if (gauge_cells < 0) gauge_cells = 0;
  if (gauge_cells > target_cells) gauge_cells = target_cells;
  const float gauge_done = gauge_start + (float)target_cells * CELL;
  const float score_start = gauge_done + WAIT_SCORE;
  float row_land[5];
  for (int r = 0; r < 5; ++r) row_land[r] = score_start + (float)r * ROW;
  const float score_land = score_start + 4.0f * ROW + SCORE_MS;
  const float rank_time = score_start + SCORE_TO_CROWN;
  const float crown_time = rank_time + (g->res_rank > 0 ? RANK_DUR : 0.0f);
  const float message_time = crown_time + (g->res_clear ? CROWN_TO_ACTION : 0.0f);

  if (score_a > 0.01f) {
  dtex_r("result/score/overlay/0.png",40+score_ox,180,903,847);
  // Result.Enso.unity: DonBack is a still sprite; the Don stands right above the nameplate
  // (ResultBoard.PlaceDon, beside: true) and slides with the page.
  dtex_r("result/bottom/chara_0/0.png",59+score_ox,606,845,355);
  player_tag(45+score_ox,933);
  don3d_draw_at(score_ox, 1.0f);
  draw_result_soul_gauge(g, gauge_cells);
  // ScoreRankAnimation.Show: the rank entrance table drives the icon and its rays; the base
  // ScoreRankView image is disabled on the result screen, so there is no static icon beside it.
  draw_rank_anim(g, score_ox, rank_time, rt);

  // Difficulty badge (ResultDifficulty0..4 = 320x96 cells in difficulty.png 1600x96).
  {
    int cid = g->sel_course;
    if (g->has_chart) cid = g->chart.course_id;
    if (cid < 0) cid = 0;
    if (cid > 4) cid = 4;
    dtex_uv("result/score/difficulty.png", (float)(cid * 320), 0.0f, 320.0f, 96.0f, 7.0f+score_ox, 156.0f,
            320.0f, 96.0f, WHITE);
  }
  // ResultBoard.DrawHighScore: the plate drops in at ScoreLandMs only for a recordable
  // improvement; best_score.txt #196@0 ty offsets it (drop, rebound, overshoot, settle) and a
  // fades it; the digits show the ScoreDifference, not the new best.
  const float hs_f = OTPV_HS_START + (rt - score_land) * 1000.0f * 0.06f;
  const float hs_ty = lumen_sample(&otpv_hs_ty, hs_f, 0.0f);
  const float hs_a = lumen_sample(&otpv_hs_a, hs_f, 1.0f);
  const int high_score_shown = (rt >= score_land) && g->res_high_diff > 0;
  if (high_score_shown) {
    const uint32_t ht = OTPV_RGBA(255, 255, 255, (uint32_t)(hs_a * 255.0f));
    const float hy = hs_ty;
    GfxTexture* hsp = skin_get("result/score/high_score.png");
    if (hsp) gfx_texture_draw_uv(hsp, 0, 0, (float)gfx_texture_width(hsp), (float)gfx_texture_height(hsp),
                                 DSX(64.0f+score_ox), DSY(266.0f+hy), DSW(448.0f), DSH(64.0f), ht);
    GfxTexture* hss = skin_get("result/score/score_shinuchi_ja.png");
    if (hss) gfx_texture_draw_uv(hss, 0, 0, (float)gfx_texture_width(hss), (float)gfx_texture_height(hss),
                                 DSX(74.0f+score_ox), DSY(274.0f+hy), DSW(420.0f), DSH(48.0f), ht);
    char b[16];
    const int n = snprintf(b, sizeof b, "%d", g->res_high_diff);
    GfxTexture* hsn = skin_get("result/score/high_score_num.png");
    if (hsn && n > 0) {
      for (int i = 0; i < n && i < 10; ++i) {
        const int d = b[n - 1 - i] - '0';
        gfx_texture_draw_uv(hsn, (float)(d * 16), 0.0f, 16.0f, 20.0f,
                            DSX(449.0f + score_ox - (float)i * 14.0f), DSY(286.0f + hy),
                            DSW(16.0f), DSH(20.0f), ht);
      }
    }
  }

  // Score: total_score_outlines (0..9) under fills (10..19), ones digit at x=392; the landing
  // pop scales both layers (result_digit_score.txt #225@0 sx, ResultBoard.DrawScore).
  if (rt >= score_land) {
    const int shown = g->score < 0 ? 0 : g->score;
    char b[16];
    const int n = snprintf(b, sizeof b, "%d", shown);
    const float s = lumen_pop(&otpv_score_sx, score_land, rt);
    const float dw = 64.0f * s, dh = 82.0f * s;
    GfxTexture* sn = skin_get("result/score/score_num.png");
    for (int i = 0; i < n && i < 8; ++i) {
      const int d = b[n - 1 - i] - '0';
      const float x = 392.0f + score_ox - (float)i * 46.0f - (dw - 64.0f) * 0.5f;
      const float y = 322.0f - (dh - 82.0f) * 0.5f;
      gfx_texture_draw_uv(sn, (float)(d * 64), 0.0f, 64.0f, 82.0f, DSX(x), DSY(y), DSW(dw), DSH(dh),
                          WHITE);
      gfx_texture_draw_uv(sn, (float)((d + 10) * 64), 0.0f, 64.0f, 82.0f, DSX(x), DSY(y), DSW(dw),
                          DSH(dh), WHITE);
    }
  }

  // Judge labels from max_combo_ja.png (sprite rects from its .meta).
  {
    static const float lab[5][6] = {
        {13, 250, 42, 49, 527, 288}, {13, 187, 43, 47, 527, 353},
        {12, 124, 76, 47, 526, 416}, {8, 63, 123, 47, 522, 477},
        {10, 1, 204, 48, 524, 538}};
    for (int i = 0; i < 5; ++i)
      dtex_uv("result/score/max_combo_ja.png", lab[i][0], 300-lab[i][1]-lab[i][3], lab[i][2], lab[i][3],
              lab[i][4]+score_ox, lab[i][5], lab[i][2], lab[i][3], WHITE);
  }

  // Judge values: Judge0_0..Judge4_4, ones digit at x=842 (pitch 31), rows y = 290 + 62*r.
  {
    const int vals[5] = {g->good, g->ok, g->bad, g->rolls, g->max_combo};
    for (int r = 0; r < 5; ++r) {
      if (rt < row_land[r]) continue;
      char b[16];
      const int n = snprintf(b, sizeof b, "%d", vals[r] < 0 ? 0 : vals[r]);
      const float y = 290.0f + (float)r * 62.0f;
      // ResultBoard.DrawRows: each row's digits pop (result_digit_judge.txt #147@0 sx).
      const float s = lumen_pop(&otpv_judge_sx, row_land[r], rt);
      const float dw = 36.0f * s, dh = 48.0f * s;
      for (int i = 0; i < n && i < 5; ++i) {
        const int d = b[n - 1 - i] - '0';
        gfx_texture_draw_uv(skin_get("result/score/judge_num.png"), (float)(d * 36), 0.0f,
                            36.0f, 48.0f, DSX(842.0f + score_ox - (float)i * 31.0f - (dw - 36.0f) * 0.5f),
                            DSY(y - (dh - 48.0f) * 0.5f), DSW(dw), DSH(dh), WHITE);
      }
    }
  }

  // ResultBoard.DrawCrown: crown_mc on the 60 fps container clock from CrownAtMs -- the crown
  // pops from 3x scale with a fade, a ghost expands over it (frames 13..42), and once the clip
  // nears its end the crown_loop shine sweep picks a gleam cel.
  if (g->res_crown >= 1 && rt >= crown_time) {
    const float t = (rt - crown_time) * 60.0f;
    const float f = OTPV_CROWN_START + t;
    const float ccx = 308.0f + 84.0f + score_ox, ccy = 425.0f + 84.0f;
    const char* crown_png = g->res_crown == 3 ? "result/crown/crown_dfc.png"
                          : g->res_crown == 2 ? "result/crown/crown_fc.png"
                                              : "result/crown/crown_clear.png";
    const float cs = lumen_sample(&otpv_crown_sx, f, 1.0f);
    const float ca = lumen_sample(&otpv_crown_a, f, 1.0f);
    GfxTexture* ci = skin_get(crown_png);
    if (ci && ca > 0.004f)
      gfx_texture_draw_uv(ci, 0, 0, (float)gfx_texture_width(ci), (float)gfx_texture_height(ci),
                          DSX(ccx - 84.0f * cs), DSY(ccy - 84.0f * cs), DSW(168.0f * cs),
                          DSH(168.0f * cs), OTPV_RGBA(255, 255, 255, (uint32_t)(ca * 255.0f)));
    if (t >= 13.0f && t <= 42.0f) {
      const float gs = lumen_sample(&otpv_cfx_sx, f, 1.0f);
      const float ga = lumen_sample(&otpv_cfx_a, f, 0.0f);
      GfxTexture* gf = skin_get("result/crown/crown_fade.png");
      if (gf && ga > 0.004f)
        gfx_texture_draw_uv(gf, 0, 0, (float)gfx_texture_width(gf), (float)gfx_texture_height(gf),
                            DSX(ccx - 84.0f * gs), DSY(ccy - 84.0f * gs), DSW(168.0f * gs),
                            DSH(168.0f * gs), OTPV_RGBA(255, 255, 255, (uint32_t)(ga * 255.0f)));
    }
    if (f >= OTPV_CROWN_END - 5.0f) {
      const float span = OTPV_LOOP_LAST - OTPV_LOOP_FIRST + 1.0f;
      const float k = fmodf(f - (OTPV_CROWN_END - 5.0f), span);
      int cel = -1;
      for (int i = 0; i < 3; ++i)
        if (floorf(k) >= otpv_loop_win[i][0] && floorf(k) <= otpv_loop_win[i][1]) cel = i;
      // ResultScene.ShineFrame (upstream 49f200d): the crown's own shine art swept by the light
      // band (crown/shine_clear, shine_fc, shine_dfc -- three 320 px sweep frames each), not the
      // plain gleam cel.
      if (cel >= 0) {
        const char* sh = g->res_crown == 3 ? "result/crown/shine_dfc.png"
                       : g->res_crown == 2 ? "result/crown/shine_fc.png"
                                           : "result/crown/shine_clear.png";
        GfxTexture* gl = skin_get(sh);
        if (gl) {
          gfx_set_blend(GFX_BLEND_ADD);
          gfx_texture_draw_uv(gl, (float)(cel * 320), 0.0f, 320.0f, 320.0f,
                              DSX(ccx - 160.0f), DSY(ccy - 160.0f), DSW(320.0f), DSH(320.0f),
                              OTPV_RGBA(255, 255, 255, 210));
          gfx_set_blend(GFX_BLEND_ALPHA);
        }
      }
    }
  }

  // ResultBoard.DrawMessage: msg_L_mc pops from half size to a 1.2 overshoot in 66.7 ms and
  // settles at 150 ms (result_msg.txt #277@0), image and text together.
  if (rt >= message_time) {
    int mi;
    const char* msg;
    if (g->res_crown == 3) { mi = 3; msg = "DONDERFUL COMBO"; }
    else if (g->res_crown == 2) { mi = 2; msg = "FULL COMBO"; }
    else if (g->res_crown == 1) { mi = 2; msg = "做得好哦！"; }
    else { mi = 0; msg = "再接再厉！"; }
    const float mf = OTPV_MSG_START + (rt - message_time) * 60.0f;
    const float ms = lumen_sample(&otpv_msg_sx, mf, 1.0f);
    const float ma = lumen_sample(&otpv_msg_a, mf, 1.0f);
    const uint32_t mt = OTPV_RGBA(255, 255, 255, (uint32_t)(ma * 255.0f));
    char path[64];
    snprintf(path, sizeof path, "result/crown/message/%d.png", mi);
    GfxTexture* mi_img = skin_get(path);
    if (mi_img && ma > 0.004f)
      gfx_texture_draw_uv(mi_img, 0, 0, (float)gfx_texture_width(mi_img),
                          (float)gfx_texture_height(mi_img),
                          DSX(410.0f+score_ox+260.0f-260.0f*ms), DSY(626.0f+170.0f-170.0f*ms),
                          DSW(520.0f*ms), DSH(340.0f*ms), mt);
    sel_text_fit(670.0f+score_ox, 806.0f, 50.0f*ms, 380.0f, mt, 1, GFX_FONT_TITLE, msg);
  }
  } // end score page

  if (detail_a > 0.01f) draw_result_timing_page(g, detail_ox, detail_a);

  // ResultScene FadeIn: 100 ms delay + 316.67 ms fade from black.
  if (rt < FADE_END) {
    const float fades = 1.0f - rt / FADE_END;
    gfx_rect(0.0f, 0.0f, 960.0f, 544.0f,
             OTPV_RGBA(0, 0, 0, (uint32_t)(fmaxf(0.0f, fminf(1.0f, fades)) * 255.0f)));
  }

  // Upstream PR #230 segmented page pill: ‹ 成绩 | 判定详情 › (x=372..752) + 返回选曲 (x=772..1148).
  {
    const float px = 372.0f, py = 1002.0f, pw = 380.0f, ph = 54.0f;
    gfx_round_rect(DSX(px), DSY(py), DSW(pw), DSH(ph), DSH(ph * 0.5f), OTPV_RGB(30, 22, 26));
    gfx_round_rect(DSX(px + 4.0f), DSY(py + 4.0f), DSW(pw - 8.0f), DSH(ph - 8.0f),
                   DSH(ph * 0.5f - 4.0f), OTPV_RGB(246, 240, 228));
    const float slide_p = g->res_page == 1 ? ease : (1.0f - ease);
    const float hx = px + 40.0f + slide_p * 150.0f;
    gfx_round_rect(DSX(hx), DSY(py + 7.0f), DSW(150.0f), DSH(ph - 14.0f), DSH(20.0f),
                   OTPV_RGB(238, 82, 39));
    sel_text_c(px + 22.0f, py + 27.0f, 24.0f, OTPV_RGB(50, 38, 32), 0, GFX_FONT_UI, "‹");
    sel_text_c(px + 115.0f, py + 27.0f, 24.0f, g->res_page == 0 ? WHITE : OTPV_RGB(80, 66, 58),
               0, GFX_FONT_UI, "成绩");
    sel_text_c(px + 265.0f, py + 27.0f, 24.0f, g->res_page == 1 ? WHITE : OTPV_RGB(80, 66, 58),
               0, GFX_FONT_UI, "判定详情");
    sel_text_c(px + pw - 22.0f, py + 27.0f, 24.0f, OTPV_RGB(50, 38, 32), 0, GFX_FONT_UI, "›");
    gfx_round_rect(DSX(772.0f), DSY(py), DSW(376.0f), DSH(ph), DSW(16.0f), OTPV_RGB(0, 0, 0));
    gfx_round_rect(DSX(776.0f), DSY(py + 4.0f), DSW(368.0f), DSH(ph - 8.0f), DSW(12.0f),
                   OTPV_RGB(165, 110, 38));
    sel_text_c(960.0f, py + 27.0f, 32.0f, WHITE, 1, GFX_FONT_TITLE, "返回选曲");
  }
}

void game_prepare(const OtpvGame* g) {
  if (g->don_scene != OTPV_DON_NONE) don3d_prepare();
}

void game_render(const OtpvGame* g) {
  switch (g->screen) {
    case OTPV_SCREEN_ENTRY:   render_entry(g);   break;
    case OTPV_SCREEN_SELECT:  render_select(g);  break;
    case OTPV_SCREEN_LOADING: render_loading(g); break;
    case OTPV_SCREEN_PLAY:    render_play(g);    break;
    case OTPV_SCREEN_RESULT:  render_result(g);  break;
  }
}
