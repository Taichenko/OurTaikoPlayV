#include "game_parts.h"

#include "about.h"
#include "curtain.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "draw.h"
#include "friends.h"
#include "gfx.h"
#include "ghost_select.h"
#include "grpc_line.h"
#include "hints.h"
#include "log_vita.h"
#include "modes.h"
#include "online.h"
#include "pictures.h"
#include "plate.h"
#include "remote_play.h"
#include "second_seat.h"
#include "room_result.h"
#include "skin.h"
#include "song_ahead.h"
#include "song_measure.h"
#include "stage.h"
#include "stick.h"
#include "text.h"
#include "threads_vita.h"
#include "ui_font.h"
#include "work.h"
#include "don3d.h"
#include "ending_clips.h"
#include "result_clips.h"
#include "menu_clips.h"
#include "select_clips.h"
#include "select_cells.h"
#include "rank_clips.h"
#include "play_clips.h"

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
void play_windows(const OtpvGame* g, const OtpvSeat* seat, double* good, double* ok, double* bad) {
  const int cid = seat->chart.course_id;
  if (seat->played.judge_custom) {  // PlaySettings.CustomJudgeWindows
    *good = seat->played.judge_ms[0]; *ok = seat->played.judge_ms[1]; *bad = seat->played.judge_ms[2];
  } else if (cid == 0 || cid == 1) {  // Easy / Normal
    *good = 41.7083358764648; *ok = 108.441665649414; *bad = 125.125;
  } else {
    *good = GOOD_MS; *ok = OK_MS; *bad = BAD_MS;
  }
  *good *= g->song_rate;
  *ok *= g->song_rate;
  *bad *= g->song_rate;
}

// PlayScene.audioOffset, but for the song's own.
// There is one music, and it is moved for the player at this console.
double game_audio_offset_ms(const OtpvGame* g) { return g->seats[0].played.audio_offset_ms + (double)g->measured_offset_ms; }

// PlayScene.Start: two seconds, counted from when the curtain has opened (50 + 532 ms).
// PlayScene.Begin: the countdown before the music, which starts once the curtain or the cover has opened.
double lead_in_ms(const OtpvGame* g) {
  const OtpvSeat* const seat = &g->seats[0];
  const double judge = seat->auto_play ? 0.0 : seat->played.judge_offset_ms;
  const double lead = fmax(2000.0, seat->chart.offset_ms + 2000.0 - game_audio_offset_ms(g) - fmin(0.0, judge));
  return g->dan_mode ? lead + DAN_BETWEEN_MS : lead;  // DanPlayScene.StartSong: after the doors
}
#define END_HOLD_SEC 2.0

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

void emit(OtpvGame* g, OtpvActionType act, const char* ogg, double off,
                 OtpvSongEntry* song, int slot, int score, int crown, int rank) {
  if (g->cb.on_action) {
    g->cb.on_action(g->cb.user, act, ogg, off, song, slot, score, crown, rank);
  }
}



// ScoreRankUtil.FromScore: the kiwami line (ShinuchiScoring.KiwamiThreshold) and the six rank
// lines as exact shares of it (50/60/70/80/90/95 %, no rounding).
int score_rank_from_kiwami(int score, int kiwami) {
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

static void evict_select_pictures(void) {
  skin_evict("dan_select/");
  pictures_free();
  skin_evict("song_select/");
  skin_evict("select");  // select/ and select_nijiiro/
}

// The play screen's pictures are decoded one a frame while the loading screen is up: PNGs that first
// appear in the middle of a song (a hit's sparks, GO-GO's 30 explosion frames) would each stop the
// game for several frames on the console. Only what any song can show is listed; what depends on the
// chart comes with start_song.
static const char* const PLAY_PICTURES[] = {
    "lane/lane_background.png", "lane/1p_lane_cover.png", "lane/lane_hit_circle.png", "lane/lane_score_cover.png",
    "lane/lane_difficulty.png", "lane/score_number.png", "lane/drum.png", "lane/drum_don.png", "lane/drum_kat.png",
    "lane/lane_hit_effect/0.png", "lane/lane_hit_effect/1.png", "lane/lane_hit_effect/2.png",
    "notes/notes_atlas.png", "notes/moji.png", "notes/moji_drumroll_mid.png", "notes/moji_drumroll_mid_big.png",
    "hit_effect/hit_effect_good.png", "hit_effect/hit_effect_ok.png", "hit_effect/hit_effect_good_big.png",
    "hit_effect/hit_effect_ok_big.png", "hit_effect/outer_good.png", "hit_effect/outer_ok.png",
    "hit_effect/outer_good_big.png", "hit_effect/outer_ok_big.png", "hit_effect/outer_effect_good.png",
    "hit_effect/outer_effect_ok.png", "hit_effect/judge_good.png", "hit_effect/judge_ok.png", "hit_effect/judge_bad.png",
    "hit_effect/firework.png", "gogo_time/lane_effect.png", "gogo_time/fire.png",
    "gauge/1p_unfilled.png", "gauge/1p_bar.png", "gauge/1p_bar_fade.png", "gauge/tick.png", "gauge/hit_effect.png",
    "gauge/bar_clear_transition.png", "gauge/bar_clear_transition_fade.png", "gauge/bar_clear_top.png",
    "gauge/bar_clear_bottom.png", "gauge/bar_clear_fade.png", "gauge/clear_ja.png", "gauge/clear_dark_ja.png",
    "gauge/tamashii.png", "gauge/tamashii_dark.png", "gauge/tamashii_overlay.png",
    "combo/counter.png", "combo/counter_100.png", "combo/counter_gold.png", "combo/combo_ja.png",
    "combo/combo_100_ja.png", "combo/gleam.png", "combo/announce_bg_1p.png", "combo/announce_digit_1p.png",
    "combo/announce_text.png", "judge_counter/panel.png", "judge_counter/bar.png", "judge_counter/rate_dot.png",
    "judge_counter/rate_percent.png", "rank_result_anim/s74.png", "rank_result_anim/s76.png",
    "rank_result_anim/s78.png", "rank_result_anim/s80.png", "rank_result_anim/s82.png", "rank_result_anim/s84.png",
    "rank_result_anim/s86.png"};
#define PLAY_PICTURE_COUNT ((int)(sizeof PLAY_PICTURES / sizeof *PLAY_PICTURES))
// And of the lower of two lanes.
static const char* const LOWER_PICTURES[] = {"lane/2p_lane_cover.png", "gauge/2p_unfilled.png", "gauge/2p_bar.png", "gauge/2p_bar_fade.png",
                                             "combo/announce_bg_2p.png", "combo/announce_digit_2p.png"};
#define LOWER_PICTURE_COUNT ((int)(sizeof LOWER_PICTURES / sizeof *LOWER_PICTURES))

// ---- two seats ----
static int is_second(const OtpvGame* g, const OtpvSeat* seat) { return g->second && seat != &g->seats[0]; }
static int seat_count(const OtpvGame* g) { return g->second ? 2 : 1; }
// PlayerLane.Place: whether the seat's lane is the lower one.
static int is_below(const OtpvGame* g, const OtpvSeat* seat) { return g->second && is_second(g, seat) != g->second->own_below; }
// Everything of the 3D Don between this and don_done is said of the seat's own.
static void don_of(const OtpvGame* g, const OtpvSeat* seat) { don3d_as(is_second(g, seat)); }
static void don_done(void) { don3d_as(0); }
// PlaySession.KindOf: what a note is to the eye and the ear. Where the seats share nothing a kusudama has no ball.
static int kind_of(const OtpvGame* g, const OtpvNote* n) {
  return n->kind == OTPV_NOTE_KUSUDAMA && g->second && !g->second->shares ? OTPV_NOTE_BALLOON : n->kind;
}

// A new play is loaded, whose backdrop is its own. One may still be on its way for a loading that was left.
void stage_ask_anew(OtpvGame* g) {
  g->stage_chosen = g->stage_asked = 0;
  stage_choose_give_up();
}

// PlayRequest.ScenePresets: the chart's SCENEPRESET, then those of the folders it was opened from.
static void ask_stage(OtpvGame* g, const char* own) {
  g->stage_ask.mode = g->dan_mode ? STAGE_DAN : g->practice_mode ? STAGE_PRACTICE : g->second ? STAGE_DOUBLE : STAGE_SINGLE;
  snprintf(g->stage_ask.presets[0], sizeof g->stage_ask.presets[0], "%s", own);
  if (!g->stage_ask.count) g->stage_ask.count = 1;
}

// SongLoadingScene.PrepareStage: 1 while the backdrop is being chosen and fetched, 0 once its files can be read, and
// -1 when start_song is to choose it.
static int stage_comes(OtpvGame* g) {
  if (g->stage_chosen) return 0;
  if (pictures_are_at_once()) return -1;
  StagePlan plan;
  if (!g->stage_asked) {
    if (stage_choosing() && !stage_choose_done(&plan)) return 1;  // what the loading that was left asked for is nobody's
    const char* own = "";  // the dojo's and practice's own do not ask
    if (!g->dan_mode && !g->practice_mode) {
      if (g->loading_files || !song_ahead_ready()) return 1;
      if (!song_ahead_chart(0)) return -1;
      own = song_ahead_chart(0)->preset;
    }
    ask_stage(g, own);
    g->stage_sec = 0;
    stage_choose_begin(&g->stage_ask);
    g->stage_asked = 1;
  }
  if (!stage_choose_done(&plan)) return 1;
  stage_leave(don3d_look_bytes());
  stage_use(&plan);
  stage_prepare();
  g->stage_chosen = 1;
  return 0;
}

// What the curtain says of it, and what ends the wait: SongLoadingScene.stageSeconds, or the player.
static void wait_for_stage(OtpvGame* g, float dt_sec, unsigned pressed) {
  long long received = 0, expected = 0;
  if (stage_choosing()) {
    g->stage_sec += dt_sec;
    if (g->stage_sec > 20.0f || (pressed & OTPV_BTN_CROSS)) stage_choose_give_up();
    stage_choose_progress(&received, &expected);
  }
  if (expected > 0) {
    char size[2][24], how_far[80], text[160];
    for (int i = 0; i < 2; ++i) {
      const long long bytes = i ? expected : received;
      if (bytes >= 1024 * 1024) snprintf(size[i], sizeof size[i], "%.1f MB", (double)bytes / 1048576.0);
      else snprintf(size[i], sizeof size[i], "%.0f KB", (double)bytes / 1024.0);
    }
    snprintf(how_far, sizeof how_far, "%d%% (%s/%s)", (int)(received * 100 / expected), size[0], size[1]);
    snprintf(text, sizeof text, tr("背景 %s"), how_far);
    curtain_status(text, 0);
  } else if (g->stage_said) {
    curtain_status("", 0);
  }
  g->stage_said = expected > 0;
}

static int play_picture_count(const OtpvGame* g) { return PLAY_PICTURE_COUNT + 38 + (g->second ? LOWER_PICTURE_COUNT : 0); }
static void play_picture(int i, char path[80]) {
  if (i < PLAY_PICTURE_COUNT) snprintf(path, 80, "game/%s", PLAY_PICTURES[i]);
  else if (i < PLAY_PICTURE_COUNT + 30) snprintf(path, 80, "game/gogo_time/explosion/explosion_%d.png", i - PLAY_PICTURE_COUNT);
  else if (i < PLAY_PICTURE_COUNT + 38) snprintf(path, 80, "game/gauge/tamashii_fire/%d.png", i - PLAY_PICTURE_COUNT - 30);
  else snprintf(path, 80, "game/%s", LOWER_PICTURES[i - PLAY_PICTURE_COUNT - 38]);
}
enum { PRELOAD_BEGIN, PRELOAD_SETTLE, PRELOAD_DONE = -1 };

// Brings in what the play screen needs, 0 once all of it is there: the threads do the work, and the game's helps with it
// for part of a frame, as nothing moves before the shut curtain.
#define PRELOAD_US 26000  // with the rest of the frame, two of the screen's
#define PRELOAD_STEP_US 12000  // a step is about that long at most (COPY_BYTES, HELP_PIXELS in skin.c): none begins without it
static int time_for_step(uint64_t since) { return work_clock() - since < PRELOAD_US - PRELOAD_STEP_US; }
int preload_play(OtpvGame* g) {
  char path[80];
  const uint64_t since = work_clock();
  if (g->loading_step == PRELOAD_DONE) return 0;
  if (g->loading_step == PRELOAD_BEGIN) {
    evict_select_pictures();
#ifdef OTPV_ROOMS
    if (in_round(g)) {
      if (g->room_select.on) room_select_leave(g);
      room_screen_close(&g->room);
      for (int i = 0; room_play_picture(i); ++i) skin_expect_too(room_play_picture(i));
    }
    remote_curtain_shut(g);
#endif
    if (g->second && g->second->shut) g->second->shut(g->second->of, g);
    stage_comes(g);
    for (int i = 0; i < play_picture_count(g); ++i) {  // the screen's list has most of them
      play_picture(i, path);
      skin_expect_too(path);
    }
    g->loading_step = PRELOAD_SETTLE;
    return 1;
  }
  int stage, pictures, more;
  do {
    stage = stage_comes(g);
    stage = stage > 0 ? -1 : stage ? 0 : stage_load_step();
    pictures = skin_settle();
    more = stage > 0 || pictures > 1;
    if (!more && pictures && time_for_step(since)) more = skin_help();
  } while (more && time_for_step(since));
  if (stage || pictures) return 1;
  for (int i = 0; i < play_picture_count(g); ++i) {
    play_picture(i, path);
    skin_get(path);
  }
  g->loading_step = PRELOAD_DONE;
  return 0;
}

#ifdef OTPV_ROOMS
int in_round(const OtpvGame* g) { return g->round.round != 0; }
static OtpvSongEntry* round_song(const OtpvGame* g) { return in_round(g) ? (OtpvSongEntry*)&g->round.song : NULL; }
#else
int in_round(const OtpvGame* g) { (void)g; return 0; }
static OtpvSongEntry* round_song(const OtpvGame* g) { (void)g; return NULL; }
#endif
// The song of a mode that brings its own, which the wheel's lists need not have.
static OtpvSongEntry* song_brought(const OtpvGame* g) { return in_round(g) ? round_song(g) : g->second ? g->second->song : NULL; }
OtpvSongEntry* song_played(const OtpvGame* g) {
  if (g->dan_mode) return dan_song_entry(g);
  if (song_brought(g)) return song_brought(g);
  return g->song_count > 0 ? &g->songs[g->sel_song] : NULL;
}
OtpvScreen way_back(const OtpvGame* g) { return in_round(g) ? OTPV_SCREEN_ROOM : g->second ? g->second->back : OTPV_SCREEN_SELECT; }
// A play that a room has: it is left by a plate, and the way back is to the room.
static int has_leave(const OtpvGame* g) { return in_round(g) || (g->second && g->second->leaves); }
// ResultScene.boards, the left one first.
static int board_count(const OtpvGame* g) { return g->second && g->second->both ? 2 : 1; }
static int board_seat(const OtpvGame* g, int board) { return board_count(g) == 2 && g->second->own_below ? !board : board; }
static int on_right(const OtpvGame* g, const OtpvSeat* seat) { return board_count(g) == 2 && is_below(g, seat); }
static int slot_played(const OtpvGame* g, const OtpvSeat* seat) { return g->dan_mode ? dan_song_slot(g) : seat->sel_course; }
// PlaySession.Combo: the song's own, where 段位道場's lane shows it with what it came with.
static int own_combo(const OtpvSeat* seat) { return seat->combo - seat->combo_carried; }

static int clear_cells(const OtpvGame* g, const OtpvSeat* seat);
// SoulGaugeRules.ForChart: LEVEL 0 uses the Oni clear line on any course.
static int clear_cells_of(const OtpvLoadedChart* c) { return c->level <= 0 || c->course_id >= 3 ? 40 : c->course_id == 0 ? 30 : 35; }
static void chart_pictures(const OtpvGame* g, const OtpvLoadedChart* c, void (*each)(const char* rel)) {
  char path[80];
  int balloon = 0, drumroll = 0, kusudama = 0;
  for (int i = 0; i < c->note_count; ++i) {
    const int kind = kind_of(g, &c->notes[i]);
    drumroll |= kind == 5 || kind == 6;
    balloon |= kind == 7;
    kusudama |= kind == 9;
  }
  const int clear_cell = clear_cells_of(c);
  if (!g->dan_mode) each(clear_cell == 30 ? "game/gauge/rainbow_easy.png" : clear_cell == 35 ? "game/gauge/rainbow_normal.png" : "game/gauge/rainbow_hard.png");
  each("result/score/max_combo_ja.png");  // the judge counter's words
  if (balloon || drumroll) each("game/drumroll_counter/counter.png");
  if (drumroll) each("game/drumroll_counter/bubble.png");
  if (balloon) {
    each("game/balloon/bubble.png");
    each("game/balloon/pop.png");
  }
  if (!kusudama) return;
  each("game/kusudama/renda.png");
  each("game/kusudama/counter.png");
  for (int i = 0; i < 5; ++i) {
    snprintf(path, sizeof path, "game/kusudama/kusudama/%d.png", i);
    each(path);
  }
}
static void get_picture(const char* rel) { skin_get(rel); }
void preload_for_chart(const OtpvGame* g, const OtpvSeat* seat) { chart_pictures(g, &seat->chart, get_picture); }

// The same for the other scenes, all at once under the shut cover: a picture that is first wanted in the
// middle of an animation costs that animation frames. A `%d` stands for 0 up to the number after it.
typedef struct { const char* path; int count; } Pictures;

static void each_picture(const Pictures* p, int n, void (*of)(const char* rel)) {
  char path[96];
  for (int i = 0; i < n; ++i) {
    const char* cell = strstr(p[i].path, "%d");
    if (!cell) of(p[i].path);
    for (int k = 0; cell && k < p[i].count; ++k) {
      snprintf(path, sizeof path, "%.*s%d%s", (int)(cell - p[i].path), p[i].path, k, cell + 2);
      of(path);
    }
  }
}
static void load_pictures(const Pictures* p, int n) { each_picture(p, n, get_picture); }
#define LOAD_PICTURES(list) load_pictures(list, (int)(sizeof list / sizeof *list))

// Of a result with two boards, beside what one has.
static const Pictures BOTH[] = {
    {"result/score/overlay/1.png", 0}, {"result/bottom/chara_0/1.png", 0},
    {"game/gauge/2p_unfilled.png", 0}, {"game/gauge/2p_bar.png", 0}, {"result/crown/message/4.png", 0},
    {"result/crown/message/5.png", 0}, {"result/crown/message/6.png", 0}, {"result/crown/message/7.png", 0}};
static const char* const CROWNS[3][2] = {
    {"result/crown/crown_clear.png", "result/crown/shine_clear.png"}, {"result/crown/crown_fc.png", "result/crown/shine_fc.png"},
    {"result/crown/crown_dfc.png", "result/crown/shine_dfc.png"}};

// screens.txt has a single play's; these are decoded while the last notes' screen still fades.
static int crown_of(const OtpvGame* g, const OtpvSeat* seat);

// ModifierBadgeView (Player::draw_modifiers, Nijiiro mod_badge_grid at (170,77), 44 px cells,
// 3 columns): auto first, then speed (only above x1.0, the badge of the nearest lower
// SpeedBadgeValue), doron, abekobe, and kimagure/detarame. Sizes are the sprites' own.
#define LANE_BADGES 6
static int lane_badges(const OtpvSeat* seat, const char* bd[LANE_BADGES]) {
  int nb = 0;
  if (seat->auto_play) bd[nb++] = "select_nijiiro/mod_auto.png";
  if (seat->opt_speed > 10) {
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
    for (int i = 0; i < 14; ++i) if (sbv[i] <= seat->opt_speed) best = i;
    if (best >= 0) bd[nb++] = sbd[best];
  }
  if (seat->opt_display) bd[nb++] = "game/lane/mod_doron.png";
  if (seat->opt_inverse) bd[nb++] = "game/lane/mod_abekobe.png";
  if (seat->opt_random == 1) bd[nb++] = "game/lane/mod_kimagure.png";
  else if (seat->opt_random == 2) bd[nb++] = "game/lane/mod_detarame.png";
  return nb;
}
static void expect_badges(const OtpvSeat* seat) {
  const char* badges[LANE_BADGES];
  for (int n = lane_badges(seat, badges); n-- > 0;) skin_expect_too(badges[n]);
}

static const char* option_badge_path(const OtpvSeat* seat, int row);
static void expect_boards(const OtpvGame* g) {
  skin_expect_too("result/score/high_score.png");
  skin_expect_too("result/score/high_score_num.png");
  if (board_count(g) < 2) return;
  each_picture(BOTH, (int)(sizeof BOTH / sizeof *BOTH), skin_expect_too);
  skin_expect_too("result/score/mod_sanbai.png");
  for (int b = 0; b < 2; ++b) {
    const OtpvSeat* const seat = &g->seats[b];
    const int crown = crown_of(g, seat);
    char rank[48];
    snprintf(rank, sizeof rank, "game/rank_result_anim/s%d.png", 72 + 2 * seat->play_rank);
    if (seat->play_rank > 0) skin_expect_too(rank);
    for (int i = 0; i < 2 && crown >= 1 && crown <= 3; ++i) skin_expect_too(CROWNS[crown - 1][i]);
    for (int row = 1; row <= 4; ++row)
      if (option_badge_path(seat, row)) skin_expect_too(option_badge_path(seat, row));
  }
}

static void preload_scene(const OtpvGame* g) {
  static const Pictures ENTRY[] = {
      {"entry/background/twinkle/%d.png", 2}, {"entry/side_select/credit_flash.png", 0}, {"entry/mode_select/box/0.png", 0},
      {"entry/mode_select/box/1.png", 0}, {"entry/mode_select/box/2.png", 0}, {"entry/mode_select/box/3.png", 0},
      {"entry/mode_select/box/6.png", 0}, {"entry/mode_select/box/7.png", 0},
      {"entry/mode_select/box/8.png", 0}, {"entry/mode_select/box/9.png", 0},
      {"entry/mode_select/box/10.png", 0}, {"entry/mode_select/box_highlight_center.png", 0},
#ifdef OTPV_ROOMS
      {"multi/entry_board_closed.png", 0}, {"multi/entry_board_open.png", 0},
#endif
      {"ghost/ghost_board_closed.png", 0}, {"ghost/ghost_board_open.png", 0}};
  static const Pictures REMOTE[] = {{"entry/mode_select/remote_board_closed.png", 0}, {"entry/mode_select/remote_board_open.png", 0}};
  static const Pictures WORLD[] = {{"entry/mode_select/world_board_closed.png", 0}, {"entry/mode_select/world_board_open.png", 0}};
  // Without the genres' backdrops: ten of them are more than the cache holds beside the rest.
  static const Pictures SELECT[] = {
      {"song_select/box/bar_random.png", 0}, {"song_select/box/bar_genre/%d.png", 13},
      {"song_select/yellow_box/frame_score/%d.png", 5}, {"song_select/yellow_box/star/%d.png", 5},
      {"song_select/yellow_box/s_crown_clear.png", 0},
      {"song_select/diff_select/back_ja.png", 0}, {"song_select/diff_select/option_ja.png", 0},
      {"song_select/diff_select/difficulty_bar/%d.png", 5}, {"song_select/diff_select/difficulty_star.png", 0},
      {"song_select/diff_select/ura_oni_plate.png", 0}, {"song_select/diff_select/disable.png", 0},
      {"song_select/diff_select/1p_balloon.png", 0}, {"song_select/diff_select/diff_tower_shadow/%d.png", 5},
      {"song_select/diff_select/difficulty_select_bar.png", 0}, {"song_select/modifier/top.png", 0},
      {"song_select/modifier/1p.png", 0}, {"song_select/modifier/mod_bg.png", 0},
      {"song_select/modifier/mod_bg_highlight.png", 0}, {"song_select/modifier/mod_box.png", 0},
      {"song_select/modifier/blue_arrow.png", 0}, {"song_select/modifier/mod_auto.png", 0}};
  static const Pictures RESULT[] = {
      {"result/score/overlay/0.png", 0}, {"result/bottom/chara_0/0.png", 0}, {"result/score/difficulty.png", 0},
      {"result/score/score_shinuchi_ja.png", 0}, {"result/score/max_combo_ja.png", 0}, {"result/score/judge_num.png", 0},
      {"result/score/score_num.png", 0}, {"song_select/box/bar_genre_back.png", 0}, {"game/gauge/1p_unfilled.png", 0},
      {"game/gauge/tick.png", 0}, {"game/gauge/1p_bar.png", 0}, {"game/gauge/bar_clear_transition.png", 0},
      {"game/gauge/bar_clear_top.png", 0}, {"game/gauge/bar_clear_bottom.png", 0}, {"game/gauge/tamashii.png", 0},
      {"game/gauge/tamashii_dark.png", 0}, {"game/gauge/tamashii_overlay.png", 0}, {"result/gauge/clear_ja.png", 0},
      {"result/gauge/clear_dark_ja.png", 0}, {"game/rank_result_anim/s36.png", 0}, {"game/rank_result_anim/s46.png", 0},
      {"result/crown/message/%d.png", 4}, {"result/analysis_rounded.png", 0}};
  // Of a cleared backdrop, what two boards leave out (draw_result_background).
  static const Pictures CLEAR_ALONE[] = {
      {"result/background/footer_1p.png", 0}, {"result/background/bg_fuji_clear.png", 0}, {"result/background/bg_cloud_clear_%d.png", 8}};
  static const Pictures DAN_SELECT[] = {
      {"song_select/dan_transition/background.png", 0}, {"dan_select/global/bg.png", 0}, {"dan_select/box/folder/%d.png", 7},
      {"dan_select/box/cursor.png", 0}, {"dan_select/yellow_box/total_notes_bg.png", 0}, {"dan_select/yellow_box/frame/%d.png", 7},
      {"dan_select/yellow_box/song_label/%d.png", 3}, {"dan_select/yellow_box/exam_frame.png", 0},
      {"dan_select/yellow_box/exam_gauge_box.png", 0}, {"dan_select/yellow_box/judge_box.png", 0},
      {"dan_select/yellow_box/difficulty_level/%d.png", 11}, {"dan_select/confirm_box/bg.png", 0},
      {"dan_select/confirm_box/selection_box.png", 0}, {"dan_select/confirm_box/selection_box_highlight.png", 0},
      {"dan_select/confirm_box/selection_box_outline.png", 0}, {"dan_select/confirm_box/confirmation_text.png", 0}};
  static const Pictures DAN_RESULT[] = {
      {"dan_result/background/dan_result_p1_bg.png", 0}, {"dan_result/background/dan_result_p1_board.png", 0},
      {"dan_result/background/result_2_bg.png", 0}, {"dan_result/result_info/score_box.png", 0},
      {"dan_result/result_info/unreached_ja.png", 0}, {"dan_result/result_info/counter/%d.png", 10},
      {"dan_result/result_info/score_counter/%d.png", 10}, {"dan_result/result_info/good/0.png", 0},
      {"dan_result/result_info/ok/0.png", 0}, {"dan_result/result_info/bad/0.png", 0}, {"dan_result/result_info/drumroll/0.png", 0},
      {"dan_result/exam_info/exam_bg.png", 0}, {"dan_result/exam_info/exam_badge/%d.png", 4},
      {"dan_result/exam_info/exam_overlay_1.png", 0}, {"dan_result/exam_info/exam_overlay_2.png", 0},
      {"dan_result/exam_info/exam_rainbow.png", 0}, {"dan_result/exam_info/value_counter/%d.png", 10},
      {"dan_result/tamashii/base.png", 0}, {"dan_result/tamashii/overlay.png", 0}, {"dan_result/tamashii/flame/%d.png", 8}};
  static const Pictures CLEAR[] = {
      {"result/background/bg_sky_clear.png", 0}, {"result/crown/crown_fade.png", 0}, {"result/crown/gleam.png", 0}};
  static const Pictures FULL[] = {
      {"result/gauge/tamashii_fire/%d.png", 8}};
  if (g->screen == OTPV_SCREEN_ENTRY) {
    LOAD_PICTURES(ENTRY);
    if (g->entry_modes & MODE_REMOTE_TWO_PLAYER) LOAD_PICTURES(REMOTE);
    if (g->entry_modes & MODE_WORLD) LOAD_PICTURES(WORLD);
  } else if (g->screen == OTPV_SCREEN_SELECT) LOAD_PICTURES(SELECT);
  else if (g->screen == OTPV_SCREEN_DAN_SELECT) LOAD_PICTURES(DAN_SELECT);
  else if (g->screen == OTPV_SCREEN_DAN_RESULT) LOAD_PICTURES(DAN_RESULT);
#ifdef OTPV_ROOMS
  else if (remote_result_up(g)) for (int i = 0; remote_result_picture(i); ++i) skin_get(remote_result_picture(i));
#endif
  else if (g->screen == OTPV_SCREEN_RESULT) {
    LOAD_PICTURES(RESULT);
    if (board_count(g) == 2) LOAD_PICTURES(BOTH);
    for (int b = 0; b < board_count(g); ++b) {
      const OtpvSeat* const seat = &g->seats[b];
      char rank[48];
      snprintf(rank, sizeof rank, "game/rank_result_anim/s%d.png", 72 + 2 * seat->res_rank);
      if (seat->res_rank > 0) skin_get(rank);
      if (seat->res_clear) LOAD_PICTURES(CLEAR);
      if (seat->res_clear && board_count(g) == 1) LOAD_PICTURES(CLEAR_ALONE);
      if (seat->gauge >= 10000.0) {
        LOAD_PICTURES(FULL);
        skin_get(seat->chart.course_id == 0  ? "result/gauge/rainbow_easy.png"
                 : seat->chart.course_id < 3 ? "result/gauge/rainbow_normal.png"
                                             : "result/gauge/rainbow_hard.png");
      }
      for (int i = 0; i < 2 && seat->res_crown >= 1 && seat->res_crown <= 3; ++i) skin_get(CROWNS[seat->res_crown - 1][i]);
    }
  }
}

// ChartModifiers.Apply on the notes as they were written.
static void apply_modifiers(OtpvGame* g, OtpvSeat* seat) {
  // PlayOptions/ChartModifiers: あべこべ first, then 気まぐれ / でたらめ colour flips.
  // (ドロン and speed are applied in the renderer, as in OurTaikoPlay.)
  for (int i = 0; i < seat->chart.note_count; ++i) {
    OtpvNote* n = &seat->chart.notes[i];
    n->kind = n->plain_kind;
    if (n->kind < 1 || n->kind > 4) continue;
    if (seat->opt_inverse) {
      if (n->kind == 1) n->kind = 2;
      else if (n->kind == 2) n->kind = 1;
      else if (n->kind == 3) n->kind = 4;
      else if (n->kind == 4) n->kind = 3;
    }
    if (seat->opt_random) {
      unsigned h = (unsigned)i * 2654435761u ^ (unsigned)((g->dan_mode ? g->dan->song : g->sel_song) + 1) * 40503u ^ g->practice.roll * 2654435769u;
      h ^= h >> 16; h *= 2246822519u; h ^= h >> 13;
      float r = (float)(h & 0xFFFFu) / 65535.0f;
      float chance = (seat->opt_random == 2) ? 0.5f : 0.3f;
      if (r < chance) {
        if (n->kind == 1) n->kind = 2;
        else if (n->kind == 2) n->kind = 1;
        else if (n->kind == 3) n->kind = 4;
        else if (n->kind == 4) n->kind = 3;
      }
    }
  }
  songlib_assign_moji(&seat->chart);
}

void set_rules(OtpvSeat* seat) {
  // ---- Core rules, taken from OurTaikoPlay's source rather than approximated ----------------
  // ShinuchiScoring.Of(chart) (TJAParser): c hits per second of drumroll by course; a roll's hit
  // budget ceil(9*floor(c*t)/8); balloons and kusudamas count min(BalloonHits, reserve(their
  // length)); A = 100*(B + H); 良 = max(10, 10*ceil((1e6 - A)/(10N))); 可 = 良/2 rounded down to
  // 10; kiwami line = max(1e6, N*良 + A). No judged notes: 良 = 1,000,000.
  int route_notes[3] = {0, 0, 0};  // ShinuchiScoring.RouteNotes
  {
    const int cid = seat->chart.course_id;
    const double rate = cid == 0 ? 6.0 : cid == 1 ? 7.5 : cid == 2 ? 10.0 : 15.0;
    long long judgeable = 0, balloon_budget = 0;
    double roll_ms = 0.0;
    for (int i = 0; i < seat->chart.note_count; ++i) {
      const OtpvNote* nt = &seat->chart.notes[i];
      if (nt->kind == OTPV_NOTE_MINE || nt->kind == OTPV_NOTE_ADLIB) continue;  // ShinuchiScoring.IsJudgeable
      const int judged = !note_is_long(nt);
      if (judged)
        for (int r = 0; r < 3; ++r) route_notes[r] += branch_on_route(&seat->chart, nt->branch, nt->route, r);
      // N, B and T count the common notes and each branch's Master route.
      if (!branch_on_route(&seat->chart, nt->branch, nt->route, OTPV_ROUTE_MASTER)) continue;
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
    seat->base_good_score = (int)good;
    seat->base_ok_score = (int)ok;
    seat->kiwami_threshold = (int)kiwami;
  }

  // SoulGaugeRules.ForChart(course, level) + SoulGauge's increments (OpenTaiko CAct演奏ゲージ共通):
  // GaugeRate/DamageRate by stars (0..7 70.7% / .625; 8 70% / .625; 9+ 75% / 2.0), per-route
  // increments volume {1, .5, -damage} from 10000 / (N*GaugeRate/100) / 100, truncated to four
  // decimals (float, as MathF.Truncate in SoulGauge); N is the route's own note count.
  {
    const int level = (int)floor(seat->chart.level);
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
        seat->gauge_inc[route][j] = truncf(v * 10000.0f) / 10000.0f;
      }
    }
  }
}

// PlayerLane.ResetEffects, StopAttempt: nothing of what was hit goes on.
static void clear_effects(OtpvGame* g, OtpvSeat* seat) {
  seat->flash_l_don = seat->flash_r_don = seat->flash_l_ka = seat->flash_r_ka = 0.0f;
  seat->last_judge = 0;
  seat->judge_timer = 0.0f;
  seat->timing_ms = -1e12;
  seat->ring_timer = 0.0f;
  seat->ring_kind = 0;
  seat->active_roll_idx = -1;
  seat->roll_counter = 0;
  seat->roll_counter_timer = 0.0f;
  seat->active_balloon_rem = 0;
  seat->active_balloon_total = 0;
  seat->balloon_timer = 0.0f;
  seat->is_balloon_active = 0;
  seat->balloon_note = -1;
  seat->last_hit_kind = 0;
  seat->hit_timer = 0.0f;
  seat->hit_judge = 0;
  seat->ray_ms = -1e12;
  seat->ray_good = 0;
  seat->combo_announce_timer = 0.0f;
  seat->combo_announce_val = 0;
  seat->fly_next = 0;
  seat->landed_timer = 0.0f;
  seat->landed_kind = 0;
  seat->balloon_pop_timer = 0.0f;
  g->kusudama_active = 0;
  g->kusudama_popped = 0;
  g->kusudama_rem = 0;
  g->kusudama_ball = -1;
  g->kusudama_first_s = g->kusudama_last_s = g->kusudama_popped_s = 0.0;
  seat->drum_squeeze_timer = 0.0f;
  memset(seat->fly_notes, 0, sizeof seat->fly_notes);
  for (int i = 0; i < 16; ++i) seat->trail_start_ms[i] = -1e12;
  seat->trail_next = 0;
  seat->miss_streak = 0;
  don_of(g, seat);
  don3d_lane(is_below(g, seat));
  don3d_reset();
  don_done();
}

// PlayerLane.ResetAttempt, with a new PlaySession's counters.
static void reset_attempt(OtpvGame* g, OtpvSeat* seat) {
  seat->score = 0;
  seat->score_pop = 0;
  seat->score_pop_timer = 0.0f;
  seat->combo = seat->combo_carried = seat->combo_top = 0;
  seat->max_combo = 0;
  seat->good = 0;
  seat->ok = 0;
  seat->bad = 0;
  seat->rolls = 0;
  seat->gauge = 0.0;
  seat->adlib_good = seat->adlib_ok = seat->mines = 0;
  seat->play_rank = 0;
  seat->play_rank_changed_ms = 0.0;
  for (int i = 0; i < 16; ++i) {
    seat->score_adds[i].start_ms = -1e12;
    seat->score_adds[i].points = 0;
  }
  seat->score_add_next = 0;
  seat->offset_sum = 0.0;
  seat->offset_count = 0;
  seat->hit_offset_count = 0;
  seat->input_count = 0;
  seat->auto_used = seat->auto_play;
  seat->res_high_diff = 0;
  seat->res_page = 0;
  seat->res_page_t = 1.0f;
  seat->combo_pop = 0.0f;
  seat->full_gauge_sec = 0.0f;
  seat->gauge_prev_points = 0.0;
  seat->gauge_cell_changed_ms = -1e12;
  seat->expr_open_start = seat->expr_fast_start = seat->expr_angry_start = NAN;
  seat->auto_flash_right = 1;
  seat->press_count = seat->pad_faces = 0;
  seat->press_age_ms = 0;
  seat->judged_ms = g->song_ms;
  clear_effects(g, seat);
}

// BranchLaneView.SetImmediate
static void place_branch_lane(OtpvSeat* seat, double ms) {
  seat->lane_route = seat->lane_prev_route = branch_display_at(&seat->chart, ms);
  seat->lane_animating = 0;
  seat->lane_changed_ms = 0.0;
}

// The notes of a chart that was just read, as the seat's options have them.
static void prepare_notes(OtpvGame* g, OtpvSeat* seat) {
  for (int i = 0; i < seat->chart.note_count; ++i) seat->chart.notes[i].plain_kind = seat->chart.notes[i].kind;
  if (g->second && g->second->prepare && g->second->prepare(g->second->of, seat, is_second(g, seat))) return;
  if (seat->opt_inverse || seat->opt_random) apply_modifiers(g, seat);
}

// PlayScene.AddLane: what a play is judged by. A recorded one is judged as it was played: its times have the judge's
// offset taken off, and only plays by the standard windows are kept.
static void take_settings(const OtpvGame* g, OtpvSeat* seat) {
  seat->played = g->settings;
  if (g->second) seat->played.judge_custom = 0;  // PlayMode.StandardRules
  if (in_round(g)) seat->played.judge_custom = seat->auto_play = 0;  // MultiMode.StandardRules; the offsets stay the player's
  if (!seat->recorded) return;
  seat->played.judge_offset_ms = seat->played.judge_custom = 0;
  seat->auto_play = 0;
}

// PlayerLane.Prepare: a chart that was just put on a seat, from its start. `next`: the lane is as a song of 段位道場 left it.
static void begin_seat(OtpvGame* g, OtpvSeat* seat, int next) {
  seat->ending_crown = seat->no_ending = 0;
  seat->gogo_active = 0;
  seat->cur_bpm = seat->chart.bpm > 0 ? seat->chart.bpm : 120.0;
  set_rules(seat);
  reset_attempt(g, seat);
  branch_reset(&seat->branch, &seat->chart);
  seat->kadon_waiting = -1;
  seat->lane_route = seat->lane_prev_route = OTPV_ROUTE_NORMAL;
  seat->lane_animating = 0;
  seat->lane_changed_ms = 0.0;
  seat->gogo_timer = -1.0f;  // no fireworks before the first #GOGOSTART
  seat->prev_gogo = 0;
  if (next) return;
  seat->stage_clear_alpha = 0.0f;
  seat->stage_shade = 1.0f;
}

static void enter_practice(OtpvGame* g);

// Which charts a play of the song is of (songs' own numbers for the courses).
static void charts_played(const OtpvGame* g, ChartAsk asks[2]) {
  asks[0] = (ChartAsk){slot_played(g, &g->seats[0]), g->second ? g->second->own_side : -1};
  asks[1] = (ChartAsk){g->second ? g->second->course : -1, g->second ? g->second->side : -1};
}

// PlayScene.AddLane for the second seat, whose chart was read with the player's.
static void seat_second(OtpvGame* g, const OtpvLoadedChart* chart) {
  OtpvSeat* const seat = &g->seats[1];
  if (seat->has_chart) songlib_free_chart(&seat->chart);
  seat->chart = *chart;
  seat->has_chart = seat->recorded = 1;
  seat->sel_course = g->second->course;
  preload_for_chart(g, seat);
  prepare_notes(g, seat);
}

void start_song(OtpvGame* g) {
  OtpvSeat* const seat = &g->seats[0];
  if (!song_played(g)) return;
  const int next = g->dan_mode && g->dan->song > 0;  // on the lane as the song before left it
  const int was = work_on(WORK_CHART);
  evict_select_pictures();
  if (seat->has_chart) {
    songlib_free_chart(&seat->chart);
    seat->has_chart = 0;
  }
  OtpvSongEntry* s = song_played(g);
  SongAhead read = {0};
  if (g->dan_mode) {
    seat->chart = g->dan->charts[g->dan->song];
    g->dan->has_chart[g->dan->song] = 0;
    if (g->settings.lyrics) read.lyrics = lyrics_load(!s->server ? seat->chart.lyrics : g->dan->lyrics[g->dan->song]);
  } else {
    ChartAsk asks[2];
    charts_played(g, asks);
    song_ahead_take(s, asks, g->settings.lyrics, s->server ? g->online_lyrics : NULL, s->server ? g->online_background : NULL, &read);
    if (!read.has_chart) {
      work_on(was);
      return;
    }
    seat->chart = read.charts[0];
  }
  seat->has_chart = 1;
  if (!g->stage_chosen) {
    StagePlan plan;
    const char* presets[STAGE_ASKED];
    ask_stage(g, seat->chart.preset);
    for (int i = 0; i < g->stage_ask.count; ++i) presets[i] = g->stage_ask.presets[i];
    stage_choose_here(presets, g->stage_ask.count, g->stage_ask.mode, g->stage_ask.seed, &plan);
    stage_leave(don3d_look_bytes());
    stage_use(&plan);
    g->stage_chosen = 1;
  }
  g->has_picture = stage_picture_show(&read.picture);
  lyrics_free(g->lyrics);
  g->lyrics = read.lyrics;
  if (g->lyrics) text_looks_forget();
  if (!g->keeps_picture) g->picture_on = g->settings.picture;
  g->keeps_picture = 0;
  stage_show_picture(g->picture_on);
  preload_for_chart(g, seat);

  g->practice.roll = 0;
  prepare_notes(g, seat);
  if (g->second) {
    seat_second(g, &read.charts[1]);
    OtpvLoadedChart* const charts[2] = {&seat->chart, &g->seats[1].chart};
    if (g->second->shares) balls_share(&g->balls, charts);
  }
  work_on(was);

  g->screen = OTPV_SCREEN_PLAY;
  g->paused = 0;
  g->pause.open = 0;
  g->song_rate = 1.0;
  if (!next) g->real_ms = 0.0;
  if (!next) g->pad_at_ms[0] = g->pad_at_ms[1] = -1e12;
  g->paused_ms = 0.0;
  g->song_running = 0;
  g->intro_curtain = 0;
  g->intro_curtain_t = 0.0f;
  g->ending_active = 0;
  g->ending_t = 0.0f;
  g->ending_duration = 0.0f;
  take_settings(g, seat);
  g->measured_offset_ms = 0;
  if (g->settings.auto_offset) song_measure_offset(s->ogg_path, &g->measured_offset_ms);
  g->options_played = 1;
  // PlayScene.ChartTime: offset A moves the chart against the music.
  g->song_ms = seat->chart.offset_ms - lead_in_ms(g) - game_audio_offset_ms(g);
  g->end_timer = 0.0;
  g->last_beat_idx = -100;

  begin_seat(g, seat, next);
  if (g->second) {
    take_settings(g, &g->seats[1]);
    begin_seat(g, &g->seats[1], 0);
    if (g->second->begin) g->second->begin(g->second->of, g, &g->seats[1]);
    for (int i = 0; i < 2; ++i) expect_badges(&g->seats[i]);  // a recording's options have only come with its chart
  }
  if (g->dan_mode) dan_song_started(g);
  if (!next) stage_restart();
  if (g->practice_mode) enter_practice(g);

  // Its clock stands until the curtain or the cover has opened (update_screen).
  emit(g, OTPV_ACT_START_SONG, s->ogg_path[0] ? s->ogg_path : NULL,
       seat->chart.offset_ms, s, slot_played(g, seat), (int)(lead_in_ms(g) + 0.5), 0, 0);
  emit(g, OTPV_ACT_PAUSE_SONG, NULL, 0, NULL, 0, 0, 0, 0);
}

// The next piece of the song's curtain; 0 once it is all there, -1 while a thread still reads it.
static int load_curtain(const OtpvGame* g, int wait) {
  const OtpvSongEntry* song = song_played(g);
  return curtain_load(song->title, visible_subtitle(song->subtitle), wait);
}

// Has the song's own files read while the threads bring in the rest.
static void read_song_ahead(const OtpvGame* g) {
  const OtpvSongEntry* s = song_played(g);
  ChartAsk asks[2];
  charts_played(g, asks);
  song_ahead_begin(s, asks, g->settings.lyrics, s->server ? g->online_lyrics : NULL, s->server ? g->online_background : NULL);
  emit((OtpvGame*)g, OTPV_ACT_SONG_AHEAD, s->ogg_path[0] ? s->ogg_path : NULL, 0, NULL, 0, 0, 0, 0);
  song_measure_ask(&(MeasureAsk){.path = s->ogg_path, .song = s}, g->settings.auto_offset);
}

int wait_for_measure(OtpvGame* g, const char* path, uint32_t pressed) {
  float ms;
  if (!g->settings.auto_offset || g->measure_wait == 2) return 0;
  if (song_measure_offset(path, &ms)) return 0;
  g->measure_wait = pressed & OTPV_BTN_CROSS ? 2 : 1;
  return g->measure_wait == 1;
}

// The curtain closes over the scene it leaves, and the song is loaded behind it. `files`: an online song's
// are fetched first.
#define DRESS_WAIT_SEC 6.0f
static void open_loading(OtpvGame* g, int files) {
  g->screen = OTPV_SCREEN_LOADING;
  g->loading_chart = g->settling = 0;
  g->loading_timer = 0.0f;
  g->loading_step = 0;
  g->loading_error = -1;
  g->measure_wait = 0;
  g->loading_files = files;
  g->stage_said = 0;
  stage_ask_anew(g);
  // A change of the mode goes on with what the pause menu made of the picture (PlayRequest.ForModeSwitch), and with the
  // folders the play was opened from. Upstream forgets these, and practice's song then has any backdrop but its own.
  g->keeps_picture = g->loading_over_play;
  if (!g->loading_over_play) {
    // SongSelectManager.ScenePresetsOf: the folders the board is in, the nearest first; a search lists songs out of
    // theirs, and a song that is none of the wheel's (PlayRequest.GhostBattle, MultiRound) asks for none.
    g->stage_ask.seed = g->second ? g->second->stage_seed : 0;
    g->stage_ask.count = 1;
    for (int f = g->searching || song_brought(g) ? -1 : wheel_focus(&g->wheel)->folder; f >= 0 && g->stage_ask.count < STAGE_ASKED; f = g->folders[f].parent)
      if (g->folders[f].preset[0]) memcpy(g->stage_ask.presets[g->stage_ask.count++], g->folders[f].preset, sizeof g->stage_ask.presets[0]);
  }
  expect_screen(OTPV_SCREEN_LOADING);
  if (files) online_prepare(song_played(g));
}

void load_song(OtpvGame* g) {
  if (!load_curtain(g, 0)) open_loading(g, song_played(g)->server != 0);
}

void loading_from_ghost(OtpvGame* g) {
  g->practice_mode = g->dan_mode = g->loading_over_play = 0;
  g->loading_over_ghost = 2;
  open_loading(g, song_played(g)->server != 0);
}

static int clear_cells(const OtpvGame* g, const OtpvSeat* seat) {
  return g->dan_mode ? 50 : clear_cells_of(&seat->chart);  // SoulGauge.Dan
}

// The crown the song would have if it were over now, and when it is.
static int crown_of(const OtpvGame* g, const OtpvSeat* seat) {
  if (seat->gauge < clear_cells(g, seat) * 200) return 0;
  if (seat->bad || seat->mines || !(seat->good + seat->ok)) return 1;
  return seat->ok ? 2 : 3;
}

static double ending_at_ms(const OtpvGame* g, const OtpvSeat* seat) {
  return seat->chart.duration_ms + 2000.0 + (seat->auto_play ? 0.0 : fmax(0, seat->played.judge_offset_ms * g->song_rate));
}

static int by_number(const void* a, const void* b) { return *(const int*)a - *(const int*)b; }

// ResultScene.SaveScore for a server's song, with PlayScene's PlayRecord.
OnlinePlay make_play(const OtpvGame* g, const OtpvSeat* seat, int crown) {
  const OtpvLoadedChart* c = &seat->chart;
  const int judge = seat->played.judge_offset_ms;
  int* flipped = (int*)malloc(sizeof(int) * (size_t)(c->note_count + 1));
  int flips = 0;
  for (int i = 0; i < c->note_count; ++i) {
    const OtpvNote* n = &c->notes[i];
    if (flipped && n->plain_kind >= 1 && n->plain_kind <= 4 && (n->kind != n->plain_kind) != (seat->opt_inverse != 0)) flipped[flips++] = n->number;
  }
  if (flips) qsort(flipped, (size_t)flips, sizeof *flipped, by_number);
  OnlineInput* inputs = flipped && seat->input_count <= ONLINE_MAX_INPUTS ? (OnlineInput*)malloc(sizeof *inputs * (size_t)(seat->input_count + 1)) : NULL;
  if (inputs && seat->input_count) memcpy(inputs, seat->inputs, sizeof *inputs * (size_t)seat->input_count);
  return (OnlinePlay){
      .course = c->course_id, .side = g->second && g->second->own_side > 0 && !seat->recorded ? g->second->own_side : 0, .good = seat->good, .ok = seat->ok, .bad = seat->bad, .rolls = seat->rolls, .max_combo = seat->max_combo,
      .crown = crown, .adlib_good = seat->adlib_good, .adlib_ok = seat->adlib_ok, .mines = seat->mines,
      .inputs = inputs,
      .input_count = seat->input_count,
      .audio_offset_ms = (int)rint(game_audio_offset_ms(g)) + judge, .visual_offset_ms = -judge,
      .speed = seat->opt_speed, .inverse = seat->opt_inverse, .display = seat->opt_display, .random = seat->opt_random,
      .flipped = flipped, .flipped_count = flips};
}

void free_play(OnlinePlay* play) {
  free((void*)play->inputs);
  free((void*)play->flipped);
  play->inputs = NULL;
  play->flipped = NULL;
}

// A play that goes up is first written to the memory card, whole: another thread's.
typedef struct {
  OtpvSongEntry song;  // the library may move
  OnlinePlay play;
  char match[40];
} Submission;
static Submission* s_submission;
static void submit_waiting(void* unused) {
  (void)unused;
  Submission* s = __atomic_exchange_n(&s_submission, NULL, __ATOMIC_ACQ_REL);
  if (!s) return;
  online_submit(&s->song, &s->play);
  free_play(&s->play);
  free(s);
}
static void submit_play(OtpvGame* g, OtpvSeat* seat, int crown) {
  submit_waiting(NULL);  // the play before, had its thread not come to it
  Submission* s = (Submission*)malloc(sizeof *s);
  if (!s) return;
  s->song = *song_played(g);
  s->play = make_play(g, seat, crown);
  if (g->second && g->second->match) {
    snprintf(s->match, sizeof s->match, "%s", g->second->match);
    s->play.match = s->match;
    s->play.match_seat = g->second->match_seat;
  }
  __atomic_store_n(&s_submission, s, __ATOMIC_RELEASE);
  pictures_run(submit_waiting, NULL);
}

// PlayScene.ResultOf: how the play stands. The ending shows it, then the result.
void take_result(const OtpvGame* g, OtpvSeat* seat) {
  seat->res_clear = seat->gauge >= clear_cells(g, seat) * 200;
  seat->res_crown = crown_of(g, seat);
  seat->res_rank = score_rank_from_kiwami(seat->score, seat->kiwami_threshold);
}

static int course_index(const OtpvSongEntry* s, int id) {
  for (int i = 0; i < s->num_courses; ++i)
    if (s->courses[i].course_id == id) return i;
  return -1;
}

// Where the device keeps the best of the play at hand, and shows it: the song on the lists, whichever copy was played.
// When they have no such song, that of a room is kept as itself. NULL for a ghost's then, and when what they have is
// another side of the course (OtpvCourseInfo.side), whose notes are others.
static OtpvSongEntry* song_kept(const OtpvGame* g, const OtpvSeat* seat, int* slot) {
  OtpvSongEntry* const played = song_played(g);
  OtpvSongEntry* kept = played;
  *slot = seat->sel_course;
  if (song_brought(g) && played->server) {
    int at = -1;
    for (int i = g->local_songs; i < g->song_count && at < 0; ++i) {
      if (g->songs[i].server != played->server || strcmp(g->songs[i].online_id, played->online_id)) continue;
      kept = &g->songs[i];
      at = course_index(kept, seat->chart.course_id);
    }
    if (at < 0 && has_leave(g)) kept = played, at = seat->sel_course;
    *slot = at >= 0 && (in_round(g) || kept->courses[at].side == g->second->own_side) ? at : -1;
  }
  return kept && *slot >= 0 && *slot < kept->num_courses ? kept : NULL;
}

// A full combo is kept even when the gauge failed; the screen shows none.
int stored_crown(const OtpvSeat* seat) {
  const int full_combo = seat->bad == 0 && seat->mines == 0 && seat->good + seat->ok > 0;
  return full_combo ? (seat->ok == 0 ? 3 : 2) : seat->res_crown;
}

// A seat's play into the records and onto its board. 1: a server has it as a record.
static int finish_seat(OtpvGame* g, OtpvSeat* seat) {
  take_result(g, seat);
  // OurTaikoPlay: an AUTO play is not a player record; it must not touch the best score.
  // ResultSequence.HighScore: the plate drops in only for a recordable improvement
  // (ScoreDifference > 0), showing the difference, not the new best.
  int slot = -1;
  OtpvSongEntry* const played = song_played(g);
  OtpvSongEntry* const kept = seat->recorded ? NULL : song_kept(g, seat, &slot);
  int prev_best = kept ? kept->courses[slot].best_score : 0;
  // The lists have an account's bests once the wheel has shown them, and of one side only.
  if (!seat->recorded && g->second && g->second->song && online_has_bests()) prev_best = online_best_score(played, seat->chart.course_id, g->second->own_side);
  const int recordable = !seat->auto_used && !seat->played.judge_custom && !seat->recorded;  // PlayResult.IsRecordable
  // PlayResult.ScoreDifference: nobody looks up what stood before a recording, so that all of its score is above it.
  const int above = recordable || (seat->recorded && board_count(g) == 2);
  seat->res_high_diff = above && seat->score > prev_best ? seat->score - prev_best : 0;
  const int stored = stored_crown(seat);
  // An account's bests come from its server, once that has the play; until they are here, and for a guest,
  // the device's own are shown.
  const int online = played ? played->server : 0;
  if (recordable && online) submit_play(g, seat, stored);
  const int counts[4] = {seat->good, seat->ok, seat->bad, seat->rolls};
  if (!is_second(g, seat)) memcpy(g->saved_counts, counts, sizeof counts);
  if (recordable && kept && !(online && online_has_bests())) {
    if (kept != played || !song_brought(g)) note_best(g, kept);
    emit(g, OTPV_ACT_SAVE_SCORE, NULL, 0, kept, slot, seat->score, stored, seat->res_rank);
  }
  seat->res_success_at = -1;
  seat->res_page_dir = 1;
  result_seq_begin(&seat->res_seq, (int)fmin(50, floor(seat->gauge / 200.0 + 1e-4)), seat->res_clear,
                   seat->gauge >= 10000.0, seat->res_rank > 0, seat->res_high_diff > 0);
  seat->res_page = 0;
  seat->res_page_t = 1.0f;
  double sum = 0;
  const int judged = seat->auto_used ? 0 : seat->hit_offset_count;
  for (int i = 0; i < judged; ++i) sum += seat->hit_offsets[i];
  calibration_begin(&seat->calibration, &seat->played, judged, judged ? sum / judged : 0);
  seat->calibration_failed[0] = seat->calibration_failed[1] = 0;
  return recordable && online;
}

int finish_seats(OtpvGame* g) {
  emit(g, OTPV_ACT_STOP_SONG, NULL, 0, NULL, 0, 0, 0, 0);
  // Free the stage animations (header/scene/dancers) before the result screen loads its own.
  stage_shutdown();
  const int due = finish_seat(g, &g->seats[0]);
  if (g->second) finish_seat(g, &g->seats[1]);
  g->ending_active = 0;
  if (g->second && g->second->result) g->second->result(g->second->of, g, due);
  return due;
}

static void finish_song(OtpvGame* g) {
  const int due = finish_seats(g);
  g->pointer.down = 0;  // what rested on the drum is no tap here
  g->screen = OTPV_SCREEN_RESULT;
  g->end_timer = g->res_ms = 0;
  g->res_reveal_at = g->res_fuji_at = -1;
  g->res_loops = 0;
  // ResultScene.PrepareRating: whether the player has due on the chart is asked right away.
  g->rating.open = 0;
  g->rating_due = due;
  if (g->rating_due) online_ask_vote(song_played(g));
  skin_evict("game/");
  if (!in_round(g) && !(g->second && g->second->leaves)) return;
  skin_evict("multi/");  // the scoreboard's, the plate that leaves
  pictures_free();
}

#define FLY_COUNT(seat) ((int)(sizeof (seat)->fly_notes / sizeof (seat)->fly_notes[0]))

// NoteExpression.cs tier capture (PlaySession.Resolve): when the combo lands on a tier, the note's
// own beat rounded up starts that tier's open/close alternation. A miss and a rebuild restart it.
static void note_expression_capture(OtpvSeat* seat, const OtpvNote* n) {
  const double beat = ceil(n->beat - 1e-7);
  const int combo = own_combo(seat);
  if (combo == 10) seat->expr_open_start = beat;
  if (combo == 50) seat->expr_fast_start = beat;
  if (combo == 100) seat->expr_angry_start = beat;
}
static void chart_judge_shift(const OtpvLoadedChart* c, double now_ms, double* out_x, double* out_y);
#define TEXT_STRETCH_SEC 0.166f  // TextStretch.anim, what a combo or balloon digit grows by after a hit
#define ARC_SECONDS .5001f
// NoteArcView.Spawn: off from where #JPOSSCROLL has the judge; a large note leaves a trail of sparks.
static void launch_note(OtpvGame* g, OtpvSeat* seat, int kind) {
  double dx, dy;
  chart_judge_shift(&seat->chart, g->song_ms, &dx, &dy);
  seat->fly_notes[seat->fly_next] = (OtpvFlyNote){.active=1, .kind=kind, .from={(float)dx, (float)dy}};
  seat->fly_next = (seat->fly_next+1) % FLY_COUNT(seat);
  if (!note_is_big(kind)) return;
  seat->trail_start_ms[seat->trail_next] = g->song_ms;
  seat->trail_from[seat->trail_next][0] = (float)dx;
  seat->trail_from[seat->trail_next][1] = (float)dy;
  seat->trail_next = (seat->trail_next + 1) % 16;
}

// PlayScoreRankView.ShowScore: the badge's clip starts over only when the score enters another rank.
static void show_rank(OtpvGame* g, OtpvSeat* seat) {
  const int rank = score_rank_from_kiwami(seat->score, seat->kiwami_threshold);
  if (rank == seat->play_rank) return;
  seat->play_rank = rank;
  seat->play_rank_changed_ms = g->real_ms;
}

// ScoreCounterView.Show: every increase starts a ScoreAdditionView row of its own (the rows
// overlap; a decrease clears them). Each row lives for ScoreAddition.anim's 0.4467 s.
static void score_add_push(OtpvGame* g, OtpvSeat* seat, int points) {
  if (points <= 0) return;
  const int i = seat->score_add_next;
  seat->score_adds[i].start_ms = g->real_ms;
  seat->score_adds[i].points = points;
  seat->score_add_next = (i + 1) % 16;
}

// PlayerLane.Muted, Sound.
static int heard(const OtpvGame* g, const OtpvSeat* seat) { return !is_second(g, seat) || !g->second->muted; }

static void apply_judge(OtpvGame* g, OtpvSeat* seat, int kind, double offset_ms, int note_idx) {
  const int note_kind = seat->chart.notes[note_idx].kind;
  const int mine = note_kind == OTPV_NOTE_MINE;  // PlaySession.Explode, shown as 不可
  seat->chart.notes[note_idx].state = kind;
  seat->chart.notes[note_idx].judged = ++seat->judged;
  // PlayerLane.OnJudged: a note nobody hit says nothing; 不可 is drawn for a press only.
  if (!seat->chart.notes[note_idx].missed) {
    if (!seat->silent) {
      seat->last_judge = kind;
      seat->last_offset_ms = (float)offset_ms;
      seat->judge_timer = 0.25f;  // JudgmentFade.anim
      // TimingDisplays.Shows; a press it does not show takes the text away.
      const int display = !is_second(g, seat) ? g->own.timing_display : g->second->timing ? g->settings.timing_display : TIMING_OFF;
      const int shows = display == TIMING_GOOD_AND_OK ? kind != 3 : display == TIMING_OK && kind == 2;
      seat->timing_ms = (!seat->auto_play || g->practice_mode) && !mine && shows ? g->real_ms : -1e12;  // ShowsAutoTiming
    }
    if (!mine) {
      seat->chart.notes[note_idx].timed = 1;
      seat->chart.notes[note_idx].offset_ms = (float)offset_ms;
    }
  }
  if (!seat->silent) {
    seat->ring_kind = kind;
    seat->ring_timer = 0.25f;
  }

  int add_score = 0;
  const double* gauge_inc = seat->gauge_inc[branch_gauge_route(&seat->branch, &seat->chart.notes[note_idx])];
  // PlaySession.HitTimings: every press judged on a note, 不可 too
  if (!seat->auto_play && !mine && !seat->chart.notes[note_idx].missed && seat->hit_offset_count < 4096)
    seat->hit_offsets[seat->hit_offset_count++] = (float)offset_ms;
  const double prev_points = seat->gauge;
  if (kind == 1) {
    if (note_kind == OTPV_NOTE_ADLIB) seat->adlib_good++; else seat->good++;
    seat->combo++;
    add_score = seat->base_good_score;
    seat->gauge = gauge_apply(seat->gauge, gauge_inc[0]);
    seat->offset_sum += offset_ms;
    seat->offset_count++;
    note_expression_capture(seat, &seat->chart.notes[note_idx]);
  } else if (kind == 2) {
    if (note_kind == OTPV_NOTE_ADLIB) seat->adlib_ok++; else seat->ok++;
    seat->combo++;
    add_score = seat->base_ok_score;
    seat->gauge = gauge_apply(seat->gauge, gauge_inc[1]);
    seat->offset_sum += offset_ms;
    seat->offset_count++;
    note_expression_capture(seat, &seat->chart.notes[note_idx]);
  } else {
    if (mine) seat->mines++; else seat->bad++;
    seat->combo = seat->combo_carried = 0;
    seat->gauge = gauge_apply(seat->gauge, mine ? -4.0 : gauge_inc[2]);  // SoulGauge.MineDamage
  }
  if (!mine) branch_count_judge(&seat->branch, &seat->chart.notes[note_idx], kind, add_score);
  // SoulGaugeView.SetPoints: previousPoints is the value before this judgment and a rise marks
  // cellChangedAt = time; any other change (a miss, or a judgment that raises nothing) puts it
  // out of reach, so a cell that was fading in becomes solid.
  seat->gauge_prev_points = prev_points;
  if (seat->gauge > prev_points && !seat->silent) seat->gauge_cell_changed_ms = g->song_ms;
  else seat->gauge_cell_changed_ms = -1e12;
  if (seat->gauge < 10000.0) seat->full_gauge_sec = 0;
  if (!seat->silent) stage_judged(is_below(g, seat), kind == 3, seat->cur_bpm);
  if (own_combo(seat) > seat->max_combo) seat->max_combo = own_combo(seat);
  if (seat->combo > seat->combo_top) seat->combo_top = seat->combo;
  if (add_score > 0) {
    seat->score += add_score;
    if (!seat->silent) {
      score_add_push(g, seat, add_score);
      seat->score_pop = add_score;
      seat->score_pop_timer = 0.45f;
      seat->combo_pop = TEXT_STRETCH_SEC;
    }
  }
  show_rank(g, seat);
  don_of(g, seat);
  // PlayerLane.MissStreak + DonLaneDriver.OnJudged: Bad streaks drive Miss/Miss6, every tenth
  // non-long note outside GOGO plays the Combo cheer, and any Good/Ok ends the streak.
  if (kind == 3) {
    seat->miss_streak++;
    if (!seat->gogo_active && !seat->silent && seat->miss_streak <= 6)
      don3d_react(seat->miss_streak == 6 ? DON_ANIM_MISS6 : DON_ANIM_MISS);
  } else if (kind == 1 || kind == 2) {
    seat->miss_streak = 0;
    if (!seat->gogo_active && !seat->silent && seat->combo > 0 && seat->combo % 10 == 0) don3d_react(DON_ANIM_COMBO);
  }
  don_done();
  if (seat->silent) return;
  if (kind == 1 || kind == 2) {
    seat->last_hit_kind = note_kind;
    // SpawnArc: an Ad-Lib flies as the small note of the struck drum, autoplay's as a don.
    launch_note(g, seat, note_kind != OTPV_NOTE_ADLIB ? note_kind : seat->struck_ka && !seat->auto_play ? OTPV_NOTE_KA : OTPV_NOTE_DON);
    if (note_kind == OTPV_NOTE_ADLIB && heard(g, seat)) emit(g, OTPV_ACT_SFX_ADLIB, NULL, 0, NULL, 0, 0, 0, 0);
    // HitFaceView.Play, HitRingView.Play: only 良 and 可 start them, only a large note the rays.
    seat->hit_timer = 0.35f;
    seat->hit_judge = kind;
    if (note_is_big(note_kind)) {
      seat->ray_ms = g->song_ms;
      seat->ray_good = kind == 1;
    }
  }
  if (seat->combo == 50 || (seat->combo >= 100 && seat->combo % 100 == 0)) {
    seat->combo_announce_timer = 1.7667f;
    seat->combo_announce_val = seat->combo;
    if (!heard(g, seat)) return;
    // Original combo voice files (Sounds/combo/{50,100,...}_1p.ogg).
    if (seat->combo == 50) emit(g, OTPV_ACT_SFX_COMBO_50, NULL, 0, NULL, 0, 0, 0, 0);
    else if (seat->combo >= 1000) emit(g, OTPV_ACT_SFX_COMBO_1000, NULL, 0, NULL, 0, 0, 0, 0);
    else {
      switch (seat->combo) {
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
static int note_pending(const OtpvSeat* seat, const OtpvNote* n) {
  return n->state == 0 && branch_active(&seat->chart, n->branch, n->route);
}
static int note_is_ka(const OtpvNote* n) { return n->kind == OTPV_NOTE_KA || n->kind == OTPV_NOTE_BIG_KA; }
// The notes OpenTaiko judges from the nearest, whatever the colour.
static int note_is_loose(const OtpvNote* n) { return n->kind == OTPV_NOTE_ADLIB || n->kind == OTPV_NOTE_MINE; }

// Kusudama.Required: what the members on the routes that are played ask for.
static int ball_required(const OtpvGame* g, const KusudamaBall* ball) {
  int sum = 0;
  for (int i = ball->from; i < ball->from + ball->count; ++i) {
    const OtpvLoadedChart* const c = &g->seats[g->balls.members[i].seat].chart;
    const OtpvNote* const n = &c->notes[g->balls.members[i].note];
    if (branch_active(c, n->branch, n->route)) sum += n->balloon_hits;
  }
  return sum;
}

// Kusudama.Hit: every seat's don counts toward the sum of theirs, and the one that breaks it breaks it for all. 1: that
// was this one.
static int hit_ball(OtpvGame* g, KusudamaBall* ball) {
  const int required = ball_required(g, ball);
  if (++ball->hits < required || !required || ball->broken) return 0;
  ball->broken = 1;
  for (int i = ball->from; i < ball->from + ball->count; ++i) {
    const OtpvSeat* const seat = &g->seats[g->balls.members[i].seat];
    OtpvNote* const n = &seat->chart.notes[g->balls.members[i].note];
    if (note_pending(seat, n)) n->state = 4;
  }
  return 1;
}

// KusudamaView.StillRolling: any seat; one that ends its roll early does not take the ball away.
static int ball_rolling(const OtpvGame* g, const KusudamaBall* ball) {
  for (int i = ball->from; i < ball->from + ball->count; ++i) {
    const OtpvSeat* const seat = &g->seats[g->balls.members[i].seat];
    const OtpvNote* const n = &seat->chart.notes[g->balls.members[i].note];
    if (note_pending(seat, n) && g->song_ms - seat->played.judge_offset_ms * g->song_rate >= n->time_ms) return 1;
  }
  return 0;
}

// Kusudama.Remaining, of the ball that shows.
static int kusudama_left(const OtpvGame* g) {
  if (g->kusudama_ball < 0 || g->kusudama_popped) return g->kusudama_rem;
  const KusudamaBall* const ball = &g->balls.balls[g->kusudama_ball];
  const int left = ball_required(g, ball) - ball->hits;
  return left > 0 ? left : 0;
}

// PlayerLane.HasLeft: the partner's balloon went at its tail before any hit on it was shown. A late hit counts, but
// does not bring it back.
static int has_left(const OtpvGame* g, const OtpvSeat* seat, const OtpvNote* n) {
  return is_second(g, seat) && g->second->behind && kind_of(g, n) == OTPV_NOTE_BALLOON && g->song_ms > n->end_ms &&
         seat->balloon_note != (int)(n - seat->chart.notes);
}

// PlaySession.HitLong and the views it feeds: one hit on a drumroll, balloon or kusudama.
static void hit_long(OtpvGame* g, OtpvSeat* seat, OtpvNote* n, int is_ka) {
  n->roll_hits++;
  seat->rolls++;
  seat->score += 100;
  if (!seat->silent) score_add_push(g, seat, 100);
  show_rank(g, seat);
  branch_count_long(&seat->branch, n, 100);
  const int kind = kind_of(g, n), gone = has_left(g, seat, n);
  const int of = g->balls.count && kind == OTPV_NOTE_KUSUDAMA ? ball_of(&g->balls, is_second(g, seat), (int)(n - seat->chart.notes)) : -1;
  // BalloonCounterView.IsPopped = total > 0 && hits >= total: a BALLOON 0 never pops.
  const int popped = of >= 0 ? hit_ball(g, &g->balls.balls[of]) : n->balloon_hits > 0 && n->roll_hits >= n->balloon_hits;
  if (seat->silent) {
    // PlayerLane.ShowRestored: how the long note under way stands is seen all the same.
    const int left = n->balloon_hits - n->roll_hits;
    if (n->kind == OTPV_NOTE_ROLL || n->kind == OTPV_NOTE_BIG_ROLL) {
      seat->roll_counter = n->roll_hits;
      seat->roll_counter_timer = 2.698f;
    }
    if (kind == OTPV_NOTE_BALLOON && !gone) {
      seat->is_balloon_active = left > 0 || n->balloon_hits <= 0;
      seat->balloon_note = (int)(n - seat->chart.notes);
      seat->active_balloon_total = n->balloon_hits;
      seat->active_balloon_rem = left > 0 ? left : 0;
    }
    if ((n->kind == OTPV_NOTE_BALLOON || n->kind == OTPV_NOTE_KUSUDAMA) && popped) n->state = 4;
    return;
  }
  seat->score_pop = 100;
  seat->score_pop_timer = 0.45f;
  if (n->kind == OTPV_NOTE_ROLL || n->kind == OTPV_NOTE_BIG_ROLL) {
    seat->roll_counter = n->roll_hits;
    stage_renda_hit(is_below(g, seat));
    // DrumrollCounterView: the clip (DrumrollCounter.anim) runs 2.698 s from the last hit;
    // the counter goes away when it has run out, and its last 166 ms fade the bubble.
    seat->roll_counter_timer = 2.698f;
    seat->ring_kind = 1;
    seat->ring_timer = 0.14f;
    launch_note(g, seat, (n->kind == OTPV_NOTE_BIG_ROLL ? 3 : 1) + !!is_ka);
    return;
  }
  const double now_s = g->song_ms * 0.001;
  if (kind == OTPV_NOTE_KUSUDAMA) {
    if (!g->kusudama_active || g->kusudama_popped || of != g->kusudama_ball) {  // the one before is no longer hit
      g->kusudama_active = 1;
      g->kusudama_popped = 0;
      g->kusudama_ball = of;
      g->kusudama_first_s = now_s;
    }
    g->kusudama_last_s = now_s;
    g->kusudama_rem = n->balloon_hits - n->roll_hits;
    if (g->kusudama_rem < 0) g->kusudama_rem = 0;
  } else if (!gone) {
    // BalloonCounterView.RecordHit: total, remaining and the stretch clip restart; the
    // drumroll counter is a different view (PlayerLane sends rolls there only).
    seat->is_balloon_active = 1;
    seat->balloon_note = (int)(n - seat->chart.notes);
    seat->active_balloon_total = n->balloon_hits;
    seat->active_balloon_rem = n->balloon_hits - n->roll_hits;
    if (seat->active_balloon_rem < 0) seat->active_balloon_rem = 0;
    seat->balloon_timer = 0.65f;
  }
  seat->ring_kind = 1;
  seat->ring_timer = 0.16f;
  if (popped) {
    if (kind == OTPV_NOTE_BALLOON) {
      launch_note(g, seat, OTPV_NOTE_BIG_DON);
      if (!gone) {
        seat->is_balloon_active = 0;
        seat->balloon_pop_timer = 0.166f;
      }
    } else {
      g->kusudama_popped = 1;
      g->kusudama_popped_s = now_s;
    }
    n->state = 4;
    if (is_second(g, seat) ? heard(g, seat) : seat->opt_neiro >= 0) emit(g, kind == OTPV_NOTE_BALLOON ? OTPV_ACT_SFX_BALLOON : OTPV_ACT_SFX_KUSUDAMA, NULL, 0, NULL, 0, 0, 0, 0);
  }
  // DonLaneDriver: BalloonHit on every balloon hit (first hit brings the loop, the popping
  // hit ends with BalloonSuccess); KusudamaHit starts the pump, breaks into the failure.
  if (gone) return;
  don_of(g, seat);
  if (kind == OTPV_NOTE_BALLOON) don3d_balloon_hit(g->real_ms, n->roll_hits, n->balloon_hits, popped);
  else don3d_kusu_hit(g->real_ms, g->kusudama_popped ? 1 : 0);
  don_done();
}

static void drum_feedback(OtpvGame* g, OtpvSeat* seat, int is_ka, int is_right) {
  const int sounds = seat->opt_neiro >= 0 && seat->pad_sounded != 1 + is_ka && heard(g, seat);
  seat->pad_sounded = 0;
  if (seat->silent) return;
  // DrumFlash.anim: the overlay is enabled for 0.12 s from its own hit, then off. The lane drum
  // itself never scales (it is the bottom touch DrumPad that squeezes, and only for a finger).
  if (is_ka) {
    if (is_right) seat->flash_r_ka = 0.12f; else seat->flash_l_ka = 0.12f;
    if (sounds) emit(g, OTPV_ACT_SFX_KA, NULL, 0, NULL, 0, 0, 0, 0);
  } else {
    if (is_right) seat->flash_r_don = 0.12f; else seat->flash_l_don = 0.12f;
    if (sounds) emit(g, OTPV_ACT_SFX_DON, NULL, 0, NULL, 0, 0, 0, 0);
  }
}

// PlaySession.NextInLane: the earliest pending don or ka note from `start` on; a Kadon is in both lanes.
static int next_in_lane(const OtpvSeat* seat, int ka, int start) {
  for (int i = start; i < seat->chart.note_count; ++i) {
    const OtpvNote* n = &seat->chart.notes[i];
    if (note_is_long(n) || note_is_loose(n) || !note_pending(seat, n)) continue;
    if (note_is_ka(n) == ka || n->kind == OTPV_NOTE_KADON) return i;
  }
  return -1;
}

// Where the song is for what a player's presses decide: by the clock, as they are read, and not by the time the frame
// is told, which may be up to a refresh ahead or some behind. Nothing may run out before a press of the same frame.
double play_now_ms(const OtpvGame* g, const OtpvSeat* seat) {
  if (seat->recorded) return seat->judged_ms;
  return seat->auto_play ? g->song_ms : g->song_ms + (g->late_ms - seat->press_age_ms) * g->song_rate;
}

// Offset B moves the judgment of a player's presses alone (PlaySession.Hit, AdvanceNotes).
static double judge_ms(const OtpvGame* g, const OtpvSeat* seat) {
  return seat->auto_play ? g->song_ms : play_now_ms(g, seat) - seat->played.judge_offset_ms * g->song_rate;
}

// PlaySession.KadonWaits: the first colour of Kadon `i` came less than KadonWait (50 ms) ago.
static int kadon_waits(const OtpvGame* g, const OtpvSeat* seat, int i) {
  return i >= 0 && seat->kadon_waiting == i && note_pending(seat, &seat->chart.notes[i]) &&
         judge_ms(g, seat) - seat->kadon_first_ms < 50.0 * g->song_rate;
}

// PlaySession.NearestTarget: an Ad-Lib or mine takes a press of either colour within 可. The latest
// past one hides the older notes; a past note after it within 可 comes first; past and future then go
// to the nearer when the past one is an Ad-Lib or mine, else to the past note unless only it is 不可.
// -1 when the press goes to `target`.
static int nearest_target(const OtpvGame* g, const OtpvSeat* seat, int target, double ok_ms, double bad_ms) {
  const double now = judge_ms(g, seat);
  int past = -1, future = -1;
  for (int i = 0; i < seat->chart.note_count && seat->chart.notes[i].time_ms <= now + ok_ms; ++i) {
    const OtpvNote* n = &seat->chart.notes[i];
    if (!note_is_loose(n) || !note_pending(seat, n) || now - n->time_ms > ok_ms) continue;
    if (n->time_ms <= now) past = i;
    else if (future < 0) future = i;
  }
  if (past < 0 && future < 0) return -1;
  const double offset = target >= 0 ? seat->chart.notes[target].time_ms - now : 1e30;
  const int note = fabs(offset) <= bad_ms;
  if (note && offset <= 0.0 && fabs(offset) <= ok_ms &&
      (past < 0 || seat->chart.notes[target].time_ms > seat->chart.notes[past].time_ms))
    return -1;
  const int note_first = note && offset > 0.0 &&
                         (future < 0 || seat->chart.notes[target].time_ms < seat->chart.notes[future].time_ms);
  if (past < 0) return note_first ? -1 : future;
  if (!note_first && future < 0) return past;
  const double ahead = note_first ? offset : seat->chart.notes[future].time_ms - now;
  return ahead < now - seat->chart.notes[past].time_ms ? (note_first ? -1 : future) : past;
}

// PlayerLane.Hit: every press goes into the record, whatever it hits. One more than a record may have says
// that there is none. Upstream's times count from the start of the music (chart_song_ms), not from #START.
static void record_input(OtpvGame* g, OtpvSeat* seat, int is_ka, int is_right) {
  if (g->practice_mode || !song_played(g)->server || seat->input_count > ONLINE_MAX_INPUTS) return;
  if (seat->input_count == seat->input_room) {
    const int room = seat->input_room ? seat->input_room * 2 : 4096;
    OnlineInput* more = (OnlineInput*)realloc(seat->inputs, sizeof *more * (size_t)room);
    if (!more) {
      seat->input_count = ONLINE_MAX_INPUTS + 1;
      return;
    }
    seat->inputs = more;
    seat->input_room = room;
  }
  seat->inputs[seat->input_count++] = (OnlineInput){judge_ms(g, seat) - seat->chart.offset_ms, is_ka ? (is_right ? 3 : 0) : (is_right ? 2 : 1)};
}

// PlaySession.Hit: don and ka are separate lanes, so a press judges the front of its own colour's
// lane whatever waits in the other; a press no note takes counts for a long note under it.
static void judge_press(OtpvGame* g, OtpvSeat* seat, int is_ka) {
  double good_ms, ok_ms, bad_ms;
  play_windows(g, seat, &good_ms, &ok_ms, &bad_ms);
  const double now = judge_ms(g, seat);
  int target = next_in_lane(seat, is_ka, 0);
  if (target >= 0 && now > seat->chart.notes[target].time_ms + ok_ms) {
    // A front note already past 可 yields to the next one of its lane once that one is within 可,
    // unless any other pending note lies between them.
    const int next = next_in_lane(seat, is_ka, target + 1);
    if (next >= 0 && now > seat->chart.notes[next].time_ms - ok_ms) {
      int between = 0;
      for (int i = target + 1; i < next; ++i) between |= note_pending(seat, &seat->chart.notes[i]);
      if (!between) target = next;
    }
  }
  // The other colour within the wait completes a Kadon, judged at its first hit.
  const int completes = kadon_waits(g, seat, target) && seat->kadon_first_ka != is_ka;
  const int nearest = completes ? -1 : nearest_target(g, seat, target, ok_ms, bad_ms);
  if (nearest >= 0) {
    const double d = now - seat->chart.notes[nearest].time_ms;
    const int mine = seat->chart.notes[nearest].kind == OTPV_NOTE_MINE;
    apply_judge(g, seat, mine ? 3 : fabs(d) <= good_ms ? 1 : 2, mine ? 0.0 : d, nearest);
    return;
  }
  if (target >= 0) {
    const double d = (completes ? seat->kadon_first_ms : now) - seat->chart.notes[target].time_ms;
    if (fabs(d) <= bad_ms) {
      const int result = fabs(d) <= good_ms ? 1 : fabs(d) <= ok_ms ? 2 : 3;
      if (seat->chart.notes[target].kind == OTPV_NOTE_KADON && !completes &&
          (result != 3 || kadon_waits(g, seat, target))) {
        // A 良 or 可 first hit waits; the same colour again is an empty hit. A wait that ran out
        // starts over, and the note is missed once its window passes.
        if (!kadon_waits(g, seat, target)) {
          seat->kadon_waiting = target;
          seat->kadon_first_ms = now;
          seat->kadon_first_ka = is_ka;
        }
        return;
      }
      if (seat->kadon_waiting == target) seat->kadon_waiting = -1;
      apply_judge(g, seat, result, d, target);
      return;
    }
  }
  for (int i = 0; i < seat->chart.note_count && seat->chart.notes[i].time_ms <= now; ++i) {
    OtpvNote* n = &seat->chart.notes[i];
    if (!note_is_long(n) || now > n->end_ms || !note_pending(seat, n)) continue;
    if (g->practice_mode && now < g->practice.start_ms) continue;  // PlaySession.CanHitLong
    if (is_ka && (n->kind == OTPV_NOTE_BALLOON || n->kind == OTPV_NOTE_KUSUDAMA)) continue;
    hit_long(g, seat, n, is_ka);
    return;
  }
}

static void handle_drum_hit(OtpvGame* g, OtpvSeat* seat, int is_ka, int is_right) {
  if (!seat->has_chart) return;
  seat->struck_ka = is_ka;
  drum_feedback(g, seat, is_ka, is_right);
  record_input(g, seat, is_ka, is_right);
  judge_press(g, seat, is_ka);
}

// Whether another long note of this kind is still being rolled.
static int long_running(const OtpvGame* g, const OtpvSeat* seat, int kind) {
  const double ms = seat->recorded ? seat->judged_ms : g->song_ms;
  for (int j = 0; j < seat->chart.note_count; ++j) {
    const OtpvNote* m = &seat->chart.notes[j];
    if (kind_of(g, m) == kind && note_pending(seat, m) && ms >= m->time_ms && ms <= m->end_ms) return 1;
  }
  return 0;
}

// PlaySession.AutoLongRate, AutoLongHits: autoplay strikes a drumroll 30 times a second from its start on, a
// balloon evenly so that its last hit lands on the tail, but at most 60 times a second.
// Of one that practice begins within, only the rest.
static int auto_long_hits(const OtpvGame* g, const OtpvNote* n, double ms) {
  const int counted = n->kind == OTPV_NOTE_BALLOON || n->kind == OTPV_NOTE_KUSUDAMA;
  const double start = g->practice_mode ? fmax(n->time_ms, g->practice.start_ms) : n->time_ms;
  if (ms < start) return 0;
  const double length = (n->end_ms - start) * 0.001;
  double rate = 30.0;
  if (counted && n->balloon_hits > 1) rate = length <= 0.0 ? 60.0 : fmin(60.0, (n->balloon_hits - 1) / length);
  return (int)(fmax(0.0, fmin(ms, n->end_ms) - start) * 0.001 * rate + 1e-9) + 1;
}

// PlaySession.AdvanceNotes: autoplay strikes the notes reached by `ms`, a window that passed
// makes a miss, and a long note is resolved the moment its end passes.
static void advance_notes(OtpvGame* g, OtpvSeat* seat, double ms) {
  double good_ms, ok_ms, bad_ms;
  play_windows(g, seat, &good_ms, &ok_ms, &bad_ms);
  if (!seat->auto_play) ms -= seat->played.judge_offset_ms * g->song_rate;
  for (int i = 0; i < seat->chart.note_count && seat->chart.notes[i].time_ms <= ms; ++i) {
    OtpvNote* n = &seat->chart.notes[i];
    if (!note_pending(seat, n)) continue;
    if (!note_is_long(n)) {
      if (seat->auto_play && n->kind != OTPV_NOTE_MINE) {
        // PlayerLane.OnJudged (AutoPlay): Feedback alternates the actual striking hands
        // (nextAutoRight), not the note index parity.
        drum_feedback(g, seat, note_is_ka(n), seat->auto_flash_right);
        if (n->kind == OTPV_NOTE_KADON) drum_feedback(g, seat, 1, !seat->auto_flash_right);  // both, with opposite hands
        seat->auto_flash_right = !seat->auto_flash_right;
        apply_judge(g, seat, 1, 0.0, i);
      } else if (note_is_loose(n)) {
        // Nobody hit it: it just goes, never 不可 and never a miss. A mine scrolls on.
        if (ms - n->time_ms > ok_ms) {
          n->state = 4;
          n->missed = n->kind == OTPV_NOTE_MINE;
          n->judged = ++seat->judged;
        }
      } else if (ms - n->time_ms > bad_ms) {
        n->missed = 1;
        apply_judge(g, seat, 3, bad_ms, i);
      }
      continue;
    }
    if (seat->auto_play) {
      const int due = auto_long_hits(g, n, ms);
      while (note_pending(seat, n) && n->roll_hits < due) {
        drum_feedback(g, seat, 0, seat->auto_flash_right);
        seat->auto_flash_right = !seat->auto_flash_right;
        hit_long(g, seat, n, 0);
      }
      if (!note_pending(seat, n)) continue;
    }
    if (ms <= n->end_ms) continue;
    n->state = 4;
    if (seat->silent && (n->kind == OTPV_NOTE_ROLL || n->kind == OTPV_NOTE_BIG_ROLL)) seat->roll_counter_timer = 0;
    // BalloonCounterView.ShowTime: an unpopped balloon's counter goes away at once at
    // `time > endTime` (only a popped one fades for PopFadeSeconds 166 ms).
    const int kind = kind_of(g, n);
    if (kind == OTPV_NOTE_BALLOON && seat->is_balloon_active && !long_running(g, seat, OTPV_NOTE_BALLOON)) {
      seat->is_balloon_active = 0;
      seat->active_balloon_rem = 0;
    }
    // KusudamaView.ShowTime: an unbroken ball goes away once no member is rolling any more
    // (Kusudama.IsRolling requires time >= Time && !Resolved; EndTime resolves it).
    if (kind == OTPV_NOTE_KUSUDAMA && g->kusudama_active && !g->kusudama_popped &&
        !(g->kusudama_ball < 0 ? long_running(g, seat, OTPV_NOTE_KUSUDAMA) : ball_rolling(g, &g->balls.balls[g->kusudama_ball]))) {
      g->kusudama_active = 0;
      g->kusudama_rem = 0;
    }
  }
}

// PlaySession.Advance: a long frame is split at each #LEVELHOLD, branch decision and #SECTION;
// the notes due by then are judged first.
static void play_advance(OtpvGame* g, OtpvSeat* seat) {
  const double now = play_now_ms(g, seat);
  while (seat->branch.next_event < seat->chart.event_count &&
         seat->chart.events[seat->branch.next_event].time_ms <= now) {
    advance_notes(g, seat, seat->chart.events[seat->branch.next_event].time_ms);
    branch_apply_event(&seat->branch, &seat->chart);
  }
  advance_notes(g, seat, now);
}

void advance_to(OtpvGame* g, OtpvSeat* seat, double ms, int silent) {
  if (!seat->has_chart) return;
  seat->judged_ms = ms;
  seat->silent = silent;
  play_advance(g, seat);
  seat->silent = 0;
}

// PlayerLane.ReplayHit, RemoteHit
void strike_at(OtpvGame* g, OtpvSeat* seat, double ms, int is_ka, int is_right, int silent) {
  if (!seat->has_chart) return;
  seat->struck_ka = is_ka;
  seat->judged_ms = ms;
  seat->silent = silent;
  drum_feedback(g, seat, is_ka, is_right);
  play_advance(g, seat);
  judge_press(g, seat, is_ka);
  seat->silent = 0;
}

// BranchLaneView.Select / ShowTime: BranchChange.anim runs 1.392 s from a change of the route shown.
#define BRANCH_CHANGE_MS 1392.0
static void drive_branch_lane(OtpvGame* g, OtpvSeat* seat) {
  const int next = branch_display_at(&seat->chart, seat->recorded ? g->song_ms : play_now_ms(g, seat));  // where play_advance has decided it
  if (next != seat->lane_route) {
    seat->lane_prev_route = seat->lane_route;
    seat->lane_route = next;
    seat->lane_changed_ms = g->song_ms;
    seat->lane_animating = 1;
  }
  if (g->song_ms - seat->lane_changed_ms >= BRANCH_CHANGE_MS) seat->lane_animating = 0;
}

// SceneSwitcher: the cover closes over 0.9 s, the scenes change behind it, 50 ms later it opens over
// 0.8 s with the new scene already running.
#define COVER_CLOSE_SEC 0.9f
#define COVER_WAIT_SEC 0.05f
#define COVER_OPEN_SEC 0.8f

static void enter_entry(OtpvGame* g);
static void clear_review(OtpvGame* g);
// Every step of a slider is saved. A new file and two names on the memory card take longer than a frame, so that is
// another thread's; of several that wait only the last is written.
static struct {
  pthread_mutex_t lock;
  OtpvSettings settings;
  char path[256];
  int waits, failed;
} s_save = {.lock = PTHREAD_MUTEX_INITIALIZER};
static void save_waiting(void* arg);

// A scene begins behind the shut cover or curtain, which stays shut until a frame of it had all its pictures and
// characters: its first one waited for each of them before, a third of a second long, and more came while it opened.
#define WHOLE_WAIT_SEC 1.5f  // it opens then all the same
static void hide_scene(OtpvGame* g) {
  g->hidden_sec = 0;
  g->hidden_frames = 0;
  g->settling = 1;
  skin_missing();
  text_missing();
}
#ifdef OTPV_ROOMS
#define HIDES !remote_scene_whole(g)
#else
#define HIDES 0
#endif
static int scene_whole(OtpvGame* g, float dt_sec) {
  ++g->hidden_frames;
  if (g->hidden_sec < 0) {
    text_missing();  // nobody has seen that frame either
    return 1;
  }
  const int copies = skin_settle() > 1, pictures = skin_missing(), texts = text_missing(), more = copies || pictures || texts || HIDES;
  g->hidden_sec += dt_sec;
  if (more && g->hidden_sec < WHOLE_WAIT_SEC) return 0;
  if (more) log_line("screen %d opens after %d ms with %d pictures and %d texts missing", (int)g->screen, (int)(g->hidden_sec * 1000), pictures, texts);
  g->hidden_sec = -1;
  return 1;
}

// What there is before the songs are known.
static void begin_game(OtpvGame* g, const char* songs_dir, const char* scores_path, const char* settings_path,
                       OtpvCallbacks cb) {
  memset(g, 0, sizeof *g);
  sync_make(&s_save.lock, NULL);  // before the network starts
  songlib_prepare();
  g->cb = cb;
  if (songs_dir) snprintf(g->songs_dir, sizeof g->songs_dir, "%s", songs_dir);
  if (scores_path) snprintf(g->scores_path, sizeof g->scores_path, "%s", scores_path);
  if (settings_path) snprintf(g->settings_path, sizeof g->settings_path, "%s", settings_path);
  if (scores_path) {  // the courses' attempts, next to the scores
    const char* slash = strrchr(scores_path, '/');
    snprintf(g->dan_path, sizeof g->dan_path, "%.*sdan_attempts.txt", slash ? (int)(slash + 1 - scores_path) : 0, scores_path);
    char scan[sizeof g->dan_path];
    snprintf(scan, sizeof scan, "%.*ssongs.cache", slash ? (int)(slash + 1 - scores_path) : 0, scores_path);
    songlib_keep_scan(scan);
  }
  settings_load(&g->settings, settings_path);
  lang_choose(g->settings.language);
  g->lang = lang_now();
  g->own = g->settings;
  g->account_version = -1;
  g->fps = -1;
  g->search_home = g->search_scope = -1;
  g->loading_error = -1;
  g->song_rate = 1.0;
  for (int i = 0; i < OTPV_SEATS; ++i) {
    reset_options(g, &g->seats[i]);
    g->seats[i].diff_focus = 3;
    g->seats[i].last_course = -1;
  }
  g->sel_song = 0;
}

void read_library(OtpvGame* g) {
  g->songs = (OtpvSongEntry*)malloc(sizeof(OtpvSongEntry) * (OTPV_MAX_LOCAL_SONGS + 1));
  if (!g->songs) return;
  g->song_count = songlib_scan(g->songs_dir[0] ? g->songs_dir : NULL, g->songs, OTPV_MAX_LOCAL_SONGS, g->folders, &g->folder_count);
  OtpvSongEntry* fitted = (OtpvSongEntry*)realloc(g->songs, sizeof(OtpvSongEntry) * (size_t)(g->song_count + 1));
  if (fitted) g->songs = fitted;
  memset(&g->songs[g->song_count], 0, sizeof *g->songs);  // room_song's
  g->local_songs = g->song_count;
  g->local_folders = g->folder_count;
  g->local_lists = songlib_link_folders(g->songs, g->song_count, g->folders, g->folder_count);
  songlib_load_scores(g->scores_path[0] ? g->scores_path : NULL, g->songs, g->song_count);
  online_leave_front(g->local_songs);
}

void open_library(OtpvGame* g) {
  if (!g->songs) return;
  wheel_reset(&g->wheel, g->songs, g->folders, g->folder_count);
  // Prefer Oni when available so the Song Select preview looks iconic
  if (g->song_count > 0) {
    g->seats[0].sel_course = (g->songs[0].num_courses >= 4) ? 3 : (g->songs[0].num_courses - 1);
  }
}

void game_init(OtpvGame* g, const char* songs_dir, const char* scores_path, const char* settings_path,
               OtpvCallbacks cb) {
  begin_game(g, songs_dir, scores_path, settings_path, cb);
  enter_entry(g);
  g->cover = 2;  // the first scene comes out from under the cover too
  g->cover_t = -COVER_WAIT_SEC;
  expect_screen(OTPV_SCREEN_ENTRY);
  preload_scene(g);
  read_library(g);
  open_library(g);
}

void game_init_title(OtpvGame* g, const char* songs_dir, const char* scores_path, const char* settings_path,
                     OtpvCallbacks cb, void (*also)(void)) {
  begin_game(g, songs_dir, scores_path, settings_path, cb);
  enter_entry(g);  // as it will be, for draw_entry_ahead
  title_begin(g, also);
}

void game_fini(OtpvGame* g) {
  title_end(g);
  play_with(g, NULL);
  friends_forget();
  dan_free(g);
  ghost_select_free();
  pictures_stop();
  save_waiting(NULL);  // what its thread has not come to
  submit_waiting(NULL);
  songlib_write_scores(NULL);
  plate_free();
  clear_review(g);
  practice_free(&g->practice.at);
  scrub_free(&g->practice.map);
  song_ahead_drop();
  lyrics_free(g->lyrics);
  g->lyrics = NULL;
  songlib_free_search(g->songs, g->local_songs);  // the servers' songs have theirs from g->online
  if (!g->online) free(g->songs);  // else they are in its block
  free(g->local_lists);
  free(g->found_folders);
  free(g->found_songs);
  online_free_library(g->online);
  for (int i = 0; i < OTPV_SEATS; ++i) {
    OtpvSeat* const seat = &g->seats[i];
    if (seat->has_chart) songlib_free_chart(&seat->chart);
    seat->has_chart = 0;
    free(seat->inputs);
    seat->inputs = NULL;
    seat->input_count = seat->input_room = 0;
  }
  g->songs = NULL;
  g->song_count = g->local_songs = 0;
}

// SongScores.Get: the servers' songs show the account's bests, or the device's own without them.
static int bests_shown(OtpvGame* g) {
  const int version = online_bests_version();
  if (!g->online || version == g->bests_version) return 0;
  g->bests_version = version;
  OtpvSongEntry* songs = g->songs + g->local_songs;
  const int count = g->song_count - g->local_songs;
  if (!online_bests(songs, count, &g->online->index)) songlib_show_scores(songs, count, &g->online->index);
  return 1;
}

// The device keeps a best of this song: it is looked at from now on where only those that may have one are.
void note_best(OtpvGame* g, const OtpvSongEntry* song) {
  const ptrdiff_t at = g->online ? song - (g->songs + g->local_songs) : -1;
  if (at >= 0 && at < g->online->index.songs) g->online->index.scored[at] = 1;
}

static int show_bests(OtpvGame* g) {
  const int was = work_on(WORK_LISTS), done = bests_shown(g);
  work_on(was);
  return done;
}

// The servers' lists go after the device's own songs, whose places stay.
static int library_taken(OtpvGame* g) {
  OnlineLibrary* library = online_take_library();
  if (!library) return 0;
  int count = library->song_count, folders = library->folder_count;
  if (count > WHEEL_MAX_SONGS - g->local_songs) count = WHEEL_MAX_SONGS - g->local_songs;
  if (folders > OTPV_MAX_FOLDERS - g->local_folders) folders = OTPV_MAX_FOLDERS - g->local_folders;
  if (library->front < g->local_songs) {  // it always leaves enough
    online_free_library(library);
    return 0;
  }
  // The device's few songs move in before the servers' thousands, which stay where the other thread has made them.
  OtpvSongEntry* const songs = library->songs - g->local_songs;
  memcpy(songs, g->songs, sizeof(OtpvSongEntry) * (size_t)g->local_songs);
  if (!g->online) free(g->songs);
  g->songs = songs;
  for (int i = 0; i < count; ++i) songs[g->local_songs + i].folder += g->local_folders;
  for (int f = 0; f < folders; ++f) {
    OtpvFolder* folder = &g->folders[g->local_folders + f];
    *folder = library->folders[f];
    if (folder->parent >= 0) folder->parent += g->local_folders;
    int* listed = library->lists + (folder->songs - library->lists);
    int kept = 0;
    for (int i = 0; i < folder->song_count; ++i)
      if (listed[i] < count) listed[kept++] = listed[i] + g->local_songs;
    folder->song_count = kept;
  }
  g->song_count = g->local_songs + count;
  g->folder_count = g->local_folders + folders;
  if (library->lang != lang_now()) {  // they were made just before it was changed
    songlib_name_songs(songs + g->local_songs, count);
    songlib_name_folders(g->folders + g->local_folders, folders);
  }
  online_free_library(g->online);
  g->online = library;
  g->bests_version = -1;
  show_bests(g);
  return 1;
}

int take_online_library(OtpvGame* g) {
  const int was = work_on(WORK_LISTS), done = library_taken(g);
  work_on(was);
  return done;
}

// DifficultyCursor.VisibleCourses: Oni and Ura share the fourth column.
static int course_visible(const OtpvGame* g, const OtpvSeat* seat, int id) {
  const OtpvSongEntry* s = &g->songs[g->sel_song];
  return course_index(s, id) >= 0 && !(id == 3 && seat->diff_ura) && !(id == 4 && !seat->diff_ura);
}

static void focus_course(OtpvGame* g, OtpvSeat* seat, int id) {
  seat->diff_focus = id;
  if (id >= 0) seat->sel_course = course_index(&g->songs[g->sel_song], id);
}

// DifficultyCursor.Initial: the highest visible course not above the last one decided on, else the
// lowest; Back before any was.
static void new_course_cursor(OtpvGame* g, OtpvSeat* seat) {
  const OtpvSongEntry* s = &g->songs[g->sel_song];
  seat->diff_ura = course_index(s, 4) >= 0 && (seat->diff_ura || course_index(s, 3) < 0);
  const int desired = seat->last_course > 3 ? 3 : seat->last_course;
  int pick = -2;
  // In a search the course it was for comes first.
  if (g->searching && (g->query.difficulty || g->query.level))
    for (int i = 0; i < s->num_courses; ++i) {
      const OtpvCourseInfo* c = &s->courses[i];
      if (g->query.difficulty ? c->course_id != g->query.difficulty - 1 : (int)c->level != g->query.level) continue;
      if (c->course_id != 4 || pick < 0 || seat->diff_ura) pick = c->course_id;
    }
  if (pick >= 3) seat->diff_ura = pick == 4;
  if (pick >= 0) {
    focus_course(g, seat, pick);
    return;
  }
  if (desired >= 0) {
    for (int id = 0; id <= 4; ++id)
      if (course_visible(g, seat, id) && (id > 3 ? 3 : id) <= desired) pick = id;
    for (int id = 0; id <= 4 && pick < 0; ++id)
      if (course_visible(g, seat, id)) pick = id;
  }
  seat->sel_course = 0;
  focus_course(g, seat, pick);
}

static int has_ura_switch(const OtpvGame* g) {
  const OtpvSongEntry* s = &g->songs[g->sel_song];
  return course_index(s, 3) >= 0 && course_index(s, 4) >= 0;
}

// SongSelectScene.UraChangeMs and UraSwapMs: the shared column's flip, and when the card behind it changes.
#define URA_CHANGE_MS 1500.0
#define URA_SWAP_MS 450.0
static const OtpvCells* ura_flip(int to_ura) { return to_ura ? &otpv_ura_to_ura : &otpv_ura_to_oni; }
static int cell_sheet(const OtpvCells* book, int frame) { return book->order[frame] / (book->columns * book->rows); }

// The flip's cells are 10 MB each way. Two sheets of either wait while the courses are chosen from; the others are read
// while it runs, two ahead of the one shown, and go once they have been.
enum { URA_SHEETS_KEPT = 2 };
static int want_ura_sheet(const OtpvCells* book, int sheet) {
  char path[80];
  snprintf(path, sizeof path, book->sheets, sheet);
  return skin_want(path);
}

static void drop_ura_sheets(const OtpvCells* book, int from, int to) {
  char path[80];
  for (int i = from < URA_SHEETS_KEPT ? URA_SHEETS_KEPT : from; i < to; ++i) {
    snprintf(path, sizeof path, book->sheets, i);
    skin_evict(path);
  }
}

static void end_ura_flip(OtpvGame* g) {
  const OtpvCells* book = ura_flip(g->seats[0].diff_ura);
  if (g->diff_ura_frame >= 0) drop_ura_sheets(book, 0, cell_sheet(book, book->frames - 1) + 1);
  g->diff_ura_at = g->diff_ura_frame = -1;
}

static void run_ura_flip(OtpvGame* g, float dt_sec) {
  OtpvSeat* const seat = &g->seats[0];
  if (g->select_phase == 1 || !has_ura_switch(g)) return;
  if (g->diff_ura_at >= 0) {
    const OtpvCells* book = ura_flip(seat->diff_ura);
    const double turn = g->sel_ms - g->diff_ura_at;
    if (turn >= URA_CHANGE_MS) {
      end_ura_flip(g);
      return;
    }
    const int frame = (int)(turn / URA_CHANGE_MS * book->frames), sheet = cell_sheet(book, frame);
    if (want_ura_sheet(book, sheet)) {
      if (g->diff_ura_frame >= 0) drop_ura_sheets(book, cell_sheet(book, g->diff_ura_frame), sheet);
      g->diff_ura_frame = frame;
    } else g->diff_ura_at += dt_sec * 1000.0;  // it is late: the flip waits, not the game
    const int last = cell_sheet(book, book->frames - 1);
    for (int i = sheet + 1; i <= sheet + 2 && i <= last; ++i) want_ura_sheet(book, i);
  }
  if (g->select_phase == 2)
    for (int i = 0; i < 2 * URA_SHEETS_KEPT; ++i)
      if (!want_ura_sheet(ura_flip((i & 1) ^ !seat->diff_ura), i >> 1)) return;
}

// 1: it flips. Not again before the card has changed, so that a hasty second press does not undo the first.
static int toggle_ura_course(OtpvGame* g, OtpvSeat* seat) {
  if (!has_ura_switch(g) || (g->diff_ura_at >= 0 && g->sel_ms - g->diff_ura_at < URA_SWAP_MS)) return 0;
  end_ura_flip(g);
  seat->diff_ura = !seat->diff_ura;
  focus_course(g, seat, seat->diff_ura ? 4 : 3);
  g->diff_ura_at = g->sel_ms;
  run_ura_flip(g, 0);
  emit(g, OTPV_ACT_SFX_URA_SWITCH, NULL, 0, NULL, 0, 0, 0, 0);
  return 1;
}

static void course_left(OtpvGame* g, OtpvSeat* seat) {
  if (seat->diff_focus == -2) return;
  if (seat->diff_focus == -1) { focus_course(g, seat, -2); return; }
  for (int id = seat->diff_focus - 1; id >= 0; --id)
    if (course_visible(g, seat, id)) { focus_course(g, seat, id); return; }
  focus_course(g, seat, -1);
}

static void course_right(OtpvGame* g, OtpvSeat* seat) {
  if (seat->diff_focus >= 3 && has_ura_switch(g)) {  // upstream flips the shared column on the tenth press
    toggle_ura_course(g, seat);
    return;
  }
  if (seat->diff_focus == -2) { focus_course(g, seat, -1); return; }
  for (int id = seat->diff_focus + 1; id <= 4; ++id)
    if (course_visible(g, seat, id)) { focus_course(g, seat, id); return; }
}

// OptionMenu.Change: the sets, then 無音, around.
static int neiro_step(int neiro, int direction) {
  return (neiro + 1 + direction + NEIRO_SETS + 1) % (NEIRO_SETS + 1) - 1;
}

// OptionMenu.IsGreyed: 演奏スキップ in single play. Here also 自動 in a room, where a round is played by hand whatever it
// says (MultiMode.StandardRules).
static int in_room(const OtpvGame* g);
static int option_greyed(const OtpvGame* g, int row) { return row == 5 || (row == 0 && in_room(g)); }

static void change_option_value(OtpvGame* g, OtpvSeat* seat, int direction) {
  if (seat->option_closing || option_greyed(g, seat->option_row)) return;
  switch (seat->option_row) {
    case 0: seat->auto_play = !seat->auto_play; break;
    case 1: seat->opt_speed = option_step_speed(seat->opt_speed, direction); break;
    case 2: seat->opt_display = !seat->opt_display; break;
    case 3: seat->opt_inverse = !seat->opt_inverse; break;
    case 4: seat->opt_random = (seat->opt_random + direction + 3) % 3; break;
    case 6:
      seat->opt_neiro = neiro_step(seat->opt_neiro, direction);
      if (seat->opt_neiro >= 0) emit(g, OTPV_ACT_SFX_DON, NULL, 0, NULL, 0, 0, 0, 0);  // OnOptionChanged: a taste of it
      break;
  }
  seat->opt_nudge_dir = direction;
  seat->opt_nudge_timer = 0.25f;
}

// ---------------------------------------------------------------- song select
#define COURSE_FADE_DELAY_MS 400.0
#define COURSE_FADE_MS 483.0
#define VIEW_FADE_SEC 0.15f  // SongJacketView, ScoreTableView
#define OPTION_SLIDE_SEC 0.33333f

static float course_fade(const OtpvGame* g) {
  if (g->select_phase == 1) return 0.0f;
  const double t = (g->sel_ms - g->wheel.chosen_at - COURSE_FADE_DELAY_MS) / COURSE_FADE_MS;
  return t < 0 ? 0.0f : t > 1 ? 1.0f : (float)t;
}

void sfx(OtpvGame* g, OtpvActionType act) { emit(g, act, NULL, 0, NULL, 0, 0, 0, 0); }

// ScoreTableView.Count's order: Kiwami, Gold, Pink, Purple, White, Bronze, Silver, Clear, FullCombo,
// Donderful, over the folder's courses (PlayerDefaults.ScoreTableCourses, ScoreTableScope).
static void count_scores(OtpvGame* g, int folder) {
  static const int rank_slot[8] = {-1, 4, 5, 6, 1, 2, 3, 0};
  memset(g->table_counts, 0, sizeof g->table_counts);
  const Wheel* w = &g->wheel;
  const int courses = g->own.table_courses;
  if (g->own.table_scope == TABLE_ALL) folder = OTPV_MAX_FOLDERS;
  for (int f = w->first_folder; f < w->folder_count; ++f) {
    if (folder == OTPV_MAX_FOLDERS ? w->folders[f].playlist
                                   : !wheel_in_folder(w, f, folder) || (f != folder && w->folders[f].playlist)) continue;
    for (int i = 0; i < w->folders[f].song_count; ++i) {
      const int song = w->folders[f].songs[i], online = song - g->local_songs;
      if (online >= 0 && g->online && !g->online->index.scored[online]) continue;
      const OtpvSongEntry* s = &g->songs[song];
      for (int c = 0; c < s->num_courses; ++c) {
        const OtpvCourseInfo* ci = &s->courses[c];
        if (courses == TABLE_ONI_AND_URA ? ci->course_id < 3 : ci->course_id != courses - TABLE_EASY) continue;
        if (ci->best_rank >= 1 && ci->best_rank <= 7) ++g->table_counts[rank_slot[ci->best_rank]];
        if (ci->best_crown >= 1 && ci->best_crown <= 3) ++g->table_counts[6 + ci->best_crown];
      }
    }
  }
}

// A new Entry: whoever plays joins again. Its boards are made once.
static void enter_entry(OtpvGame* g) {
  g->screen = OTPV_SCREEN_ENTRY;
  g->entry_modes = modes_shown(&g->settings);
  g->entry_board_count = 0;
  for (int board = 0; board < ENTRY_BOARDS; ++board) {
    const int mode = board == ENTRY_REMOTE ? MODE_REMOTE_TWO_PLAYER : board == ENTRY_WORLD ? MODE_WORLD : 0;
    if (!mode || g->entry_modes & mode) g->entry_boards[g->entry_board_count++] = board;
  }
  g->entry_auto_mode = g->entry_focus = g->entry_joined = g->entry_announced = 0;
  g->overlay.open = g->overlay.visible = 0;
  g->page_card.open = g->page_card.visible = 0;
  g->pointer.down = 0;
  g->entry_ms = 0;
  g->expired_at = online_take_expired() ? 0 : -1;
  g->entry_asked = 0;
  g->entry_joined_at = g->entry_shown_at = g->entry_selected_at = -1;
}

// A new song select. `song` is the one it comes back from, -1 from Entry.
static void read_ahead(OtpvGame* g);
void enter_select(OtpvGame* g, int song) {
  OtpvSeat* const seat = &g->seats[0];
  g->dan_mode = 0;
  g->screen = OTPV_SCREEN_SELECT;
  show_bests(g);
  sfx(g, OTPV_ACT_SFX_VOICE_ENTER);
  g->select_phase = 1;
  g->sel_ms = 0;
  g->select_drawing = 0;
  g->select_repeat[0].stage = g->select_repeat[1].stage = 0;
  seat->option_open = seat->option_closing = 0;
  seat->diff_ura = 0;
  g->preview_of = -1;
  g->wheel.shown = 0;
  g->diff_ura_at = g->diff_ura_frame = -1;
  g->jacket_song = g->jacket_shown = -1;
  g->jacket_alpha = g->table_alpha = 0;
  g->table_folder = g->best_song = -1;
  g->search.open = 0;
  g->pointer.down = 0;
  wheel_load(&g->wheel, song, 0);
  g->strip_genre_at = 1;
  g->titled = -1;
  g->strip_late = 0;
  read_ahead(g);
}

static void leave_select(OtpvGame* g) {
  pictures_free();
  skin_evict("song_select/");
  skin_evict("select");  // select/ and select_nijiiro/
  skin_evict("dan_select/");
  g->dan_mode = 0;
  enter_entry(g);
}

// What the screen begins with is decoded while the one before it still fades (skin.h).
void expect_screen(OtpvScreen to) {
  static const char* const NAMES[] = {"entry", "select", "play", "result", "play", "dan_select", "dan_play", "dan_result", "title", "ghost", "room", "remote"};
  skin_expect(NAMES[to]);
}

static void strip_path(int strip, char path[64]);
static void draw_fps(const OtpvGame* g);
void switch_scene(OtpvGame* g, OtpvScreen to) {
  if (g->cover == 1) return;
  expect_screen(to);
#ifdef OTPV_ROOMS
  if (to == OTPV_SCREEN_RESULT && remote_play_on()) skin_expect("remote_result");
#endif
  if (to == OTPV_SCREEN_PLAY && !g->dan_mode) read_song_ahead(g);  // again
  if (to == OTPV_SCREEN_RESULT) expect_boards(g);
  if (to == OTPV_SCREEN_SELECT) {  // the list has only the first genre's
    char path[64];
    strip_path(g->strip, path);
    skin_want(path);
  }
  g->cover = 1;
  g->cover_t = 0;
  g->cover_to = to;
}

// Song select is open for a room (RoomPick). Its wheel stands without a song too: the way back is on it.
static int in_room(const OtpvGame* g) {
#ifdef OTPV_ROOMS
  return g->room_select.on || g->remote.pick;
#else
  (void)g;
  return 0;
#endif
}

void show_library(OtpvGame* g) {
  wheel_show(&g->wheel, g->folders, g->folder_count, 0);
  g->wheel.songs = g->songs;
#ifdef OTPV_ROOMS
  if (in_room(g)) g->wheel.first_folder = g->local_folders;  // SongSelectManager.Load: every player can download a room's song
#endif
}

// Back from a song, with lists that came meanwhile (an account's playlists): the wheel opens the folder it
// was in, on the song that was played.
void renew_lists(OtpvGame* g) {
  if (g->searching) return;
  const OtpvSongEntry played = g->songs[g->sel_song];
  const int home = g->wheel.reopen;
  char names[2][sizeof g->folders[0].title] = {"", ""};
  if (home >= 0) snprintf(names[0], sizeof names[0], "%s", g->folders[home].title);
  if (home >= 0 && g->folders[home].parent >= 0) snprintf(names[1], sizeof names[1], "%s", g->folders[g->folders[home].parent].title);
  if (!take_online_library(g)) return;
  for (int i = g->local_songs; played.server && i < g->song_count; ++i)
    if (g->songs[i].server == played.server && !strcmp(g->songs[i].online_id, played.online_id)) g->sel_song = i;
  if (g->sel_song >= g->song_count) g->sel_song = 0;
  show_library(g);
  for (int f = 0; f < g->folder_count && home >= 0; ++f) {
    const int parent = g->folders[f].parent;
    if (!strcmp(g->folders[f].title, names[0]) && !strcmp(parent >= 0 ? g->folders[parent].title : "", names[1])) {
      g->wheel.reopen = f;
      break;
    }
  }
}

static void login_act(OtpvGame* g, LoginAct act);

#ifdef OTPV_ROOMS
void game_open_room(OtpvGame* g) { switch_scene(g, OTPV_SCREEN_ROOM); }

static void room_act(OtpvGame* g, RoomWish wish) {
  const unsigned sounds = room_screen_sounds(&g->room);
  if (sounds & ROOM_SOUND_DON) sfx(g, OTPV_ACT_SFX_OK);
  if (sounds & ROOM_SOUND_KA) sfx(g, OTPV_ACT_SFX_MOVE);
  if (sounds & ROOM_SOUND_JOINED) sfx(g, OTPV_ACT_SFX_ROOM_JOINED);
  if (sounds & ROOM_SOUND_STARTED) sfx(g, OTPV_ACT_SFX_ENTRY_SELECT);  // MultiArt.started is the same file
  if (wish == ROOM_WISH_SIGN_IN) login_open(&g->login);
  if (wish == ROOM_WISH_LEAVE) switch_scene(g, OTPV_SCREEN_ENTRY);
}

static void enter_room(OtpvGame* g) {
  const int visit = g->screen == OTPV_SCREEN_ENTRY;
  if (visit) {
    skin_evict("entry/");
    skin_evict("ghost/ghost_board");
    skin_evict("multi/entry_board");
    skin_evict("about/");
    skin_evict("pad/");
    g->room_select.opened = 0;  // MultiDirector.BeginVisit
  } else if (in_round(g)) {
    skin_evict("result/");
    skin_evict("rating/");
    skin_evict("game/");
    pictures_free();
    stage_shutdown();
    curtain_free();
    skin_evict("global/rainbow_transition/");  // which that leaves
    skin_evict("song_select/");  // the result's page tabs are cut from one of these
    g->paused = 0;
    room_play_end(&g->round);
    if (g->room_select.on) room_select_leave(g);  // it could not be loaded
    room_screen_ready();  // among what went were some of its own
  } else if (g->screen == OTPV_SCREEN_SELECT) {
    room_select_leave(g);
  }
  g->screen = OTPV_SCREEN_ROOM;
  g->pointer.down = 0;
  g->practice_mode = 0;
  room_screen_open(&g->room, visit);
}

// MultiDirector.TryLaunch, every frame of the rooms' screen or of song select for a round: 1 from the room's word on, a
// few frames after which the curtain closes. What the player has set for the song at song select stays; the rooms'
// screen sets nothing, and the song has the player's own options.
int launch_round(OtpvGame* g) {
  OtpvSeat* const seat = &g->seats[0];
  if (!in_round(g)) {
    if (g->cover || !room_play_due(&g->room)) return 0;
    const char* code = "";
    const int at = room_song(g, &code);
    if (!room_play_begin(&g->round, &g->room, at < 0 ? NULL : &g->songs[at], code)) return 0;
    g->sel_song = at;  // where the wheel of the next round begins
    g->dan_mode = g->practice_mode = g->loading_over_play = 0;
    g->round_leave = 0;
    if (g->round.over_room) reset_options(g, seat);
    seat->auto_play = 0;
    seat->sel_course = g->round.slot;
  }
  load_song(g);
  return 1;
}

static void leave_round(OtpvGame* g) {
  emit(g, OTPV_ACT_STOP_SONG, NULL, 0, NULL, 0, 0, 0, 0);
  switch_scene(g, OTPV_SCREEN_ROOM);
}

// MultiMode.Status
static MultiPlay play_told(const OtpvGame* g, const OtpvSeat* seat) {
  return (MultiPlay){.score = seat->score, .combo = seat->combo, .max_combo = seat->max_combo, .good = seat->good, .ok = seat->ok, .bad = seat->bad,
                     .drumroll = seat->rolls, .gauge = (int)rint(fmax(0, fmin(10000, seat->gauge))), .music_time_ms = (int)fmax(0, g->song_ms)};
}

// What a round has over another play, before the frame's rules: the room goes on, and hears how this one does.
static void run_round(OtpvGame* g, float dt_sec) {
  const OtpvSeat* const seat = &g->seats[0];
  room_follow(&g->room, dt_sec);
  if (g->screen != OTPV_SCREEN_PLAY) return;
  const MultiPlay now = play_told(g, seat);
  room_play_update(&g->round, &g->room, &now, seat->gauge >= clear_cells(g, seat) * 200, g->song_running, dt_sec);
}

// Between the curtain's opening and the song (MultiMode.Ready): 1 once the room lets it begin.
static int round_begins(OtpvGame* g, int leave) {
  if (g->round.off) return 0;
  const RoundStart what = room_play_wait(&g->round, &g->room, leave);
  if (what == ROUND_IS_OFF) leave_round(g);
  return what == ROUND_BEGINS;
}

static void draw_over_round(const OtpvGame* g) {
  const MultiState* s = g->room.now;
  if (g->screen == OTPV_SCREEN_RESULT && s->has_room) {
    char text[256], left_text[64] = "", code[64];
    const int64_t left = multi_left_ms(s, grpc_now());
    snprintf(code, sizeof code, tr("房间 %s"), s->room.code);
    if (left >= 0) snprintf(left_text, sizeof left_text, tr("剩余 %d 秒"), (int)((left + 999) / 1000));
    snprintf(text, sizeof text, "%s　%s%s%s", code, room_phase_text(s->room.phase), left >= 0 ? "　" : "", left_text);
    room_line_draw(LINE_BANNER, text);
  }
  room_line_draw_at(LINE_TOAST, 960, g->screen == OTPV_SCREEN_PLAY ? ROUND_TOAST_Y : 160, room_toast_text(&g->room.toast));
}

// The line over the round's result, and the ranking that comes after it.
static void round_result_ahead(const OtpvGame* g) {
  char text[96];
  for (int phase = MULTI_LOBBY; phase <= MULTI_RESULT; ++phase) room_line_ahead(LINE_BANNER, room_phase_text(phase));
  snprintf(text, sizeof text, tr("房间 %s"), g->room.now->room.code);
  room_line_ahead(LINE_BANNER, text);
  snprintf(text, sizeof text, tr("剩余 %d 秒"), 1234567890);
  room_line_ahead(LINE_BANNER, text);
  room_result_ahead(g->room.now);
}

// `was_open`: before this frame. The press that asked for the panel is not the panel's (LoginPanel.openFrame).
static void run_login(OtpvGame* g, float dt_sec, uint32_t pressed, int was_open) {
  if (!g->login.open) return;
  login_act(g, login_input(&g->login, was_open ? pressed : 0));
  if (g->login.open) login_act(g, login_update(&g->login, dt_sec));
}

static void update_room(OtpvGame* g, float dt_sec, uint32_t pressed) {
  const int panel = g->login.open, listens = !g->cover && !panel && !in_round(g);
  room_act(g, room_screen_update(&g->room, dt_sec, plates_hold(&g->room.ui, listens ? pressed : 0, listens ? g->menu_held : 0, dt_sec)));
  if (!g->login.open && launch_round(g)) return;
  if (!g->cover && !g->login.open && room_call(g->room.now) == ROOM_CALL_CHOOSE) switch_scene(g, OTPV_SCREEN_SELECT);
  run_login(g, dt_sec, pressed, panel);
}

static void render_room(const OtpvGame* g) {
  if (g->screen == OTPV_SCREEN_REMOTE) remote_scene_draw(g);
  else room_screen_draw(&g->room);
  draw_fps(g);
  if (g->login.open && gfx_glass_ready()) login_draw(&g->login);
}
#endif

void play_with(OtpvGame* g, const SecondSeat* second) {
  static const DonDress SECOND_DON = {.look = DON_LOOK_SECOND};
  const SecondSeat* const was = g->second;
  if (was == second) return;
  g->second = second;
  if (was) {
    OtpvSeat* const seat = &g->seats[1];
    if (seat->has_chart) songlib_free_chart(&seat->chart);
    seat->has_chart = seat->recorded = 0;
    balls_free(&g->balls);
    if (was->leave) was->leave(was->of);
  }
  static const DonDress FIRST_DON = {.look = DON_LOOK_DEFAULT};
  don3d_second(!second ? NULL : second->dress ? second->dress : second->own_below ? &FIRST_DON : &SECOND_DON);
  plate_side(second && second->own_below);
  OnlinePlate plain;
  plate_wear_other(!second ? NULL : second->plate ? second->plate : online_plain_plate(!second->own_below, &plain) ? &plain : NULL);
}

static void arrive_at(OtpvGame* g);
static void arrive(OtpvGame* g) {
  login_close(&g->login);  // LoginPanel.OnSceneChanging
  arrive_at(g);
  if (g->second && g->screen != OTPV_SCREEN_PLAY && g->screen != OTPV_SCREEN_LOADING && g->screen != OTPV_SCREEN_RESULT) play_with(g, NULL);
}

static void arrive_at(OtpvGame* g) {
#ifdef OTPV_ROOMS
  if (g->cover_to == OTPV_SCREEN_ROOM) {
    enter_room(g);
    return;
  }
  if (g->cover_to == OTPV_SCREEN_REMOTE) {
    remote_scene_enter(g);
    return;
  }
  if (g->cover_to == OTPV_SCREEN_SELECT && g->remote.pick) {
    remote_select_enter(g);
    return;
  }
  if (g->cover_to == OTPV_SCREEN_SELECT && g->screen == OTPV_SCREEN_ROOM) {
    room_select_enter(g);
    return;
  }
#endif
  if (g->cover_to == OTPV_SCREEN_PLAY) {
    start_song(g);
  } else if (g->cover_to == OTPV_SCREEN_ENTRY) {
    if (g->screen == OTPV_SCREEN_DAN_SELECT) dan_leave_select(g);
    if (g->screen == OTPV_SCREEN_GHOST_SELECT) ghost_select_leave(g);
#ifdef OTPV_ROOMS
    if (g->screen == OTPV_SCREEN_ROOM) {
      room_screen_close(&g->room);
      if (g->sel_song >= g->song_count) g->sel_song = 0;  // the room's own (room_song)
      enter_entry(g);
    } else if (g->remote.on) {
      remote_scene_leave(g);
      enter_entry(g);
    } else
#endif
    if (g->screen == OTPV_SCREEN_TITLE) {  // what it has read ahead for Entry stays
      skin_evict("title/");
      enter_entry(g);
    } else if (g->screen == OTPV_SCREEN_ENTRY) {
      enter_entry(g);
    } else {
      leave_select(g);
    }
  } else if (g->cover_to == OTPV_SCREEN_DAN_RESULT) {
    dan_enter_result(g);
  } else if (g->cover_to == OTPV_SCREEN_DAN_SELECT) {
    const int from_entry = g->screen == OTPV_SCREEN_ENTRY;
    skin_evict("entry/");
    skin_evict("ghost/ghost_board");
#ifdef OTPV_ROOMS
    skin_evict("multi/entry_board");
#endif
    skin_evict("about/");
    skin_evict("pad/");
    skin_evict("dan_result/");
    skin_evict("dan_loading/");
    skin_evict("game/");
    if (!from_entry) stage_shutdown();
    g->paused = 0;
    take_online_library(g);
    dan_enter_select(g, from_entry);
  } else if (g->cover_to == OTPV_SCREEN_GHOST_SELECT) {
    ghost_select_enter(g);
  } else if (g->cover_to == OTPV_SCREEN_RESULT) {
    finish_song(g);
  } else if (g->screen == OTPV_SCREEN_ENTRY) {
    skin_evict("entry/");
    skin_evict("ghost/ghost_board");
#ifdef OTPV_ROOMS
    skin_evict("multi/entry_board");
#endif
    skin_evict("about/");
    skin_evict("pad/");
    take_online_library(g);
    g->searching = 0;
    wheel_reset(&g->wheel, g->songs, g->folders, g->folder_count);
    enter_select(g, -1);
  } else {
    skin_evict("result/");
    skin_evict("multi/");
    skin_evict("rating/");
    skin_evict("game/");
    stage_shutdown();
    curtain_free();
    g->paused = 0;
    renew_lists(g);
    enter_select(g, g->sel_song);
  }
}

// PlayerDefaults.ResetOptions: what was changed for a song left unplayed does not come along.
void reset_options(OtpvGame* g, OtpvSeat* seat) {
  seat->auto_play = g->entry_auto_mode;
  seat->opt_speed = g->own.speed;
  seat->opt_display = g->own.vanish;
  seat->opt_inverse = g->own.inverse;
  seat->opt_random = g->own.random;
  seat->opt_neiro = g->own.neiro;
  g->options_played = 0;
}

void enter_courses(OtpvGame* g) {
  OtpvSeat* const seat = &g->seats[0];
  reset_options(g, seat);
  g->sel_song = wheel_focus(&g->wheel)->song;
  end_ura_flip(g);
  new_course_cursor(g, seat);
  g->select_phase = 2;
  wheel_enter_courses(&g->wheel, g->sel_ms);
}

void close_options(OtpvSeat* seat) {
  seat->option_row = 7;
  seat->option_closing = 1;
  seat->option_timer = 0;
  seat->don_option_down = 1;
}

static void exit_courses(OtpvGame* g) {
  g->select_phase = 1;
  wheel_exit_courses(&g->wheel, g->sel_ms);
}

// ---- search (SongSelectManager.Search)

static int source_of(const OtpvGame* g, int folder) {
  while (g->folders[folder].parent >= 0) folder = g->folders[folder].parent;
  return folder;
}

static void request_search(OtpvGame* g, int source) {
  if (!g->searching) {
    g->search_home = g->wheel.open_count ? g->wheel.open[g->wheel.open_count - 1] : -1;
    g->search_scope = source;
    memset(&g->query, 0, sizeof g->query);
  }
  search_panel_open(&g->search, &g->query);
}

// SongSelectManager.Search: a server out of reach is named, what shows of it is only what was kept.
static void name_offline_servers(OtpvGame* g) {
  static const char* const NAMES[] = {"OurTaiko Fanmade", "OurTaiko Database"};
  int scope = 0;
  g->search_status[0] = 0;
  if (!g->search_scope || online_connected()) return;
  for (int i = g->local_songs; i < g->song_count && g->search_scope > 0 && !scope; ++i)
    if (source_of(g, g->songs[i].folder) == g->search_scope) scope = g->songs[i].server;
  for (int i = 0; i < 2; ++i) {
    if (scope && scope != i + 1) continue;
    const size_t n = strlen(g->search_status);
    if (n) snprintf(g->search_status + n, sizeof g->search_status - n, " · ");
    const size_t at = strlen(g->search_status);
    snprintf(g->search_status + at, sizeof g->search_status - at, tr("%s：离线"), NAMES[i]);
  }
}

// What was found in a source, headed by it and their number.
static void name_found(const OtpvGame* g, OtpvFolder* found, int count) {
  for (int i = 0; i < count; ++i)
    snprintf(found[i].title, sizeof found[i].title, "%.80s (%d)", g->folders[source_of(g, g->songs[found[i].songs[0]].folder)].title,
             found[i].song_count);
}

static void run_search(OtpvGame* g) {
  int* songs = (int*)malloc(sizeof(int) * (size_t)(g->song_count + 1));
  int* all = (int*)malloc(sizeof(int) * (size_t)(g->song_count + 1));
  OtpvFolder* folders = (OtpvFolder*)calloc(OTPV_MAX_FOLDERS, sizeof *folders);
  if (!songs || !all || !folders) {
    free(songs);
    free(all);
    free(folders);
    return;
  }
  g->query = g->search.query;
  int sources = 0, total = 0;
#ifdef OTPV_ROOMS
  const int first = in_room(g) ? g->local_folders : 0;
#else
  const int first = 0;
#endif
  for (int f = first; f < g->folder_count; ++f) {
    if (g->folders[f].parent >= 0 || (g->search_scope >= 0 && f != g->search_scope)) continue;
    int n = 0;
    for (int i = 0; i < g->song_count; ++i)
      if (source_of(g, g->songs[i].folder) == f) all[n++] = i;
    n = search_songs(&g->query, g->songs, all, n, songs + total);
    if (!n) continue;
    OtpvFolder* found = &folders[sources++];
    found->parent = -1;
    found->search = 1;
    found->songs = songs + total;
    found->song_count = n;
    total += n;
  }
  free(all);
  g->searching = 1;
  g->found_count = total;
  name_found(g, folders, sources);
  name_offline_servers(g);
  wheel_show(&g->wheel, folders, sources, 1);
  wheel_load_search(&g->wheel, g->sel_ms);
  free(g->found_folders);
  free(g->found_songs);
  g->found_folders = folders;
  g->found_songs = songs;
  g->preview_of = -1;
  g->table_folder = -1;
}

// ClearSearch: the wheel as it was, on the search board that was used.
static void clear_search(OtpvGame* g) {
  const int genre = g->wheel.genre;
  g->searching = 0;
  show_library(g);
  g->wheel.reopen = g->search_home;
  wheel_load(&g->wheel, -1, g->sel_ms);
  wheel_focus_search(&g->wheel, g->search_scope, g->sel_ms);
  g->wheel.previous_genre = genre;
  g->preview_of = -1;
  g->table_folder = -1;
}

static void search_act(OtpvGame* g, SearchAct act) {
  if (act == SEARCH_NOTHING) return;
  sfx(g, act == SEARCH_KA || act == SEARCH_TYPE ? OTPV_ACT_SFX_MOVE : OTPV_ACT_SFX_OK);
  if (act == SEARCH_TYPE) emit(g, OTPV_ACT_TYPE_KEYWORD, g->search.query.keyword, 0, NULL, 0, 0, 0, 0);
  if (act == SEARCH_SUBMIT) run_search(g);
  if (act == SEARCH_SUBMIT || act == SEARCH_CLOSE) g->search.open = 0;
}

void game_typed(OtpvGame* g, const char* text) {
  if (g->screen == OTPV_SCREEN_DAN_SELECT) dan_typed(g, text);
  else search_panel_typed(&g->search, text);
}

void open_options(OtpvGame* g, OtpvSeat* seat) {
  seat->option_open = 1;
  seat->option_closing = 0;
  seat->option_row = option_greyed(g, 0);
  seat->option_timer = seat->opt_nudge_timer = 0;
  sfx(g, OTPV_ACT_SFX_VOICE_OPTIONS);
}

void run_options(OtpvSeat* seat, float dt_sec) {
  if (!seat->option_open) return;
  seat->option_timer += dt_sec;
  if (seat->option_closing && seat->option_timer >= OPTION_SLIDE_SEC) seat->option_open = seat->option_closing = 0;
}

// OptionMenu.Confirm: to the next row, closing after the last.
static void confirm_option(OtpvGame* g, OtpvSeat* seat) {
  sfx(g, OTPV_ACT_SFX_OK);
  if (seat->option_closing || ++seat->option_row < 7) return;
  close_options(seat);
  seat->don_option_down = 0;  // SongSelectManager.Confirm raises no OptionsClosing: the Don stays as it is
}

static void step_option(OtpvGame* g, OtpvSeat* seat, int direction) {
  sfx(g, OTPV_ACT_SFX_MOVE);
  change_option_value(g, seat, direction);
}

void option_tap(OtpvGame* g, OtpvSeat* seat, int x, int y) {
  if (seat->option_closing) return;
  if (x < 5 || x >= 425 || y < 532) {
    sfx(g, OTPV_ACT_SFX_OK);
    close_options(seat);
    return;
  }
  const int row = (y - 618) / 61;
  if (y < 618 || row > 6) return;
  if (x >= 208) {  // PlayOptions.prefab: Previous and Next, over the value's two halves
    seat->option_row = row;
    step_option(g, seat, x < 300 ? -1 : 1);
  } else if (row != seat->option_row) {
    sfx(g, OTPV_ACT_SFX_MOVE);
    seat->option_row = row;
  } else {
    confirm_option(g, seat);
  }
}

// DanSelectScene.HandleInput with the panel open.
void option_input(OtpvGame* g, OtpvSeat* seat, uint32_t pressed) {
  if (seat->option_closing) return;
  const int row = !!(pressed & OTPV_BTN_DOWN) - !!(pressed & OTPV_BTN_UP);
  if (pressed & OTPV_BTN_CROSS) {
    sfx(g, OTPV_ACT_SFX_OK);
    close_options(seat);
  } else if (pressed & (OTPV_BTN_LEFT | OTPV_BTN_L)) {
    step_option(g, seat, -1);
  } else if (pressed & (OTPV_BTN_RIGHT | OTPV_BTN_R)) {
    step_option(g, seat, 1);
  } else if (row) {
    seat->option_row = (seat->option_row + row + 7) % 7;
    sfx(g, OTPV_ACT_SFX_MOVE);
  } else if (pressed & OTPV_BTN_CIRCLE) {
    confirm_option(g, seat);
  }
}

static int select_accepts(const OtpvGame* g) {
#ifdef OTPV_ROOMS
  if (room_select_blocks(g) || remote_select_blocks(g)) return 0;
#endif
  if (g->select_phase == 3 || g->select_drawing) return 0;
  return g->select_phase == 1 || course_fade(g) >= 1.0f;  // ignored while the panel fades in
}

static void select_step(OtpvGame* g, OtpvSeat* seat, int direction) {
  if (!select_accepts(g)) return;
  sfx(g, OTPV_ACT_SFX_MOVE);
  if (seat->option_open) change_option_value(g, seat, direction);
  else if (g->select_phase == 1) wheel_navigate(&g->wheel, direction, g->sel_ms);
  else if (direction < 0) course_left(g, seat);
  else course_right(g, seat);
}

// SongSelectManager.Ka skips seven boards on a ka while the wheel still scrolls. One thumb is not that quick on
// L and R: here they skip at once, and the directional buttons go board by board.
static void select_skip(OtpvGame* g, int direction) {
  sfx(g, OTPV_ACT_SFX_SKIP);
  wheel_skip(&g->wheel, direction, g->sel_ms);
}

static void draw_song(OtpvGame* g, int folder) {
  const OtpvFolder* f = &g->wheel.folders[folder];
  if (!f->song_count) return;
  static unsigned seed;
  seed = (seed ^ (unsigned)(g->sel_ms * 1000.0)) * 1664525u + 1013904223u;
  sfx(g, OTPV_ACT_SFX_SKIP);
  g->select_drawing = wheel_go_to_song(&g->wheel, f->songs[(seed >> 8) % (unsigned)f->song_count], g->sel_ms);
}

static void select_confirm(OtpvGame* g, OtpvSeat* seat) {
  if (!select_accepts(g)) return;
  if (seat->option_open) {
    confirm_option(g, seat);
    return;
  }
  sfx(g, OTPV_ACT_SFX_OK);
  if (g->select_phase == 1) {
    wheel_swipe_stop(&g->wheel, g->sel_ms);
#ifdef OTPV_ROOMS
    if (room_select_confirm(g) || remote_select_confirm(g)) return;
#endif
    const WheelBoard* b = wheel_focus(&g->wheel);
    if (b->kind == WHEEL_SEARCH) request_search(g, b->folder);
    else if (b->kind == WHEEL_FOLDER) wheel_open_folder(&g->wheel, g->sel_ms);
    else if (b->kind == WHEEL_RANDOM) draw_song(g, b->folder);
    else if (b->kind == WHEEL_SONG) enter_courses(g);
    else if (b->folder < 0 && g->searching) clear_search(g);
    else if (b->folder < 0) switch_scene(g, OTPV_SCREEN_ENTRY);
    else wheel_close_folder(&g->wheel, g->sel_ms);
    return;
  }
  if (seat->diff_focus == -2) {
#ifdef OTPV_ROOMS
    if (g->room_select.on) {
      room_select_ask_leave(g);
      return;
    }
#endif
    exit_courses(g);
  } else if (seat->diff_focus == -1) {
    open_options(g, seat);
  } else {
    seat->last_course = seat->diff_focus;
    g->select_phase = 3;
    g->voice_playing = 1;  // until the caller says otherwise
    sfx(g, OTPV_ACT_SFX_VOICE_START);
  }
}

static void select_back(OtpvGame* g) {
  OtpvSeat* const seat = &g->seats[0];
  if (seat->option_open) {
    if (!select_accepts(g) || seat->option_closing) return;
    sfx(g, OTPV_ACT_SFX_OK);
    close_options(seat);
  } else if (g->select_phase == 1 && g->wheel.open_count) {
    if (!select_accepts(g)) return;
    sfx(g, OTPV_ACT_SFX_OK);
    wheel_close_folder(&g->wheel, g->sel_ms);
  } else if (g->select_phase == 1 && g->searching) {
    if (!select_accepts(g)) return;
    sfx(g, OTPV_ACT_SFX_OK);
    clear_search(g);
  } else if (g->select_phase == 1) {
    switch_scene(g, OTPV_SCREEN_ENTRY);
  } else if (select_accepts(g)) {
    // The port's own: upstream's back key leaves for Entry from the course panel too.
    sfx(g, OTPV_ACT_SFX_OK);
    exit_courses(g);
  }
}

// KeyRepeat: at once, after 200 ms, then every 30 ms.
static int repeat_tick(OtpvGame* g, int side, int pressed) {
  int* stage = &g->select_repeat[side].stage;
  double* at = &g->select_repeat[side].fired_at;
  if (!pressed) { *stage = 0; return 0; }
  if (*stage && g->sel_ms - *at <= (*stage == 1 ? 200 : 30)) return 0;
  if (*stage < 2) ++*stage;
  *at = g->sel_ms;
  return 1;
}

static void select_input(OtpvGame* g, uint32_t pressed) {
  OtpvSeat* const seat = &g->seats[0];
  if (g->select_drawing) {
    if (wheel_scrolling(&g->wheel, g->sel_ms)) return;
    g->select_drawing = 0;
#ifdef OTPV_ROOMS
    if (remote_select_pick(g)) return;
#endif
    enter_courses(g);
    return;
  }
  if (pressed & OTPV_BTN_CROSS) { select_back(g); return; }
  const uint32_t down = g->cover ? 0 : g->menu_held | pressed;
  int left, right, skip = 0;
  if (g->select_phase == 1) {
    // Browsing, up and down move the wheel as well; a held key steps once per slide. L and R skip once a press.
    left = right = 0;
    skip = pressed & OTPV_BTN_L ? -1 : !!(pressed & OTPV_BTN_R);
    if (!wheel_scrolling(&g->wheel, g->sel_ms)) {
      left = repeat_tick(g, 0, !!(down & (OTPV_BTN_LEFT | OTPV_BTN_UP)));
      right = repeat_tick(g, 1, !!(down & (OTPV_BTN_RIGHT | OTPV_BTN_DOWN)));
    }
  } else {
    g->select_repeat[0].stage = g->select_repeat[1].stage = 0;
    left = !!(pressed & (OTPV_BTN_LEFT | OTPV_BTN_L));
    right = !!(pressed & (OTPV_BTN_RIGHT | OTPV_BTN_R)) && !left;
  }
  const int row = !!(pressed & OTPV_BTN_DOWN) - !!(pressed & OTPV_BTN_UP);
  if (skip) select_skip(g, skip);
  else if (left) select_step(g, seat, -1);
  else if (right) select_step(g, seat, 1);
  else if (row && seat->option_open && !seat->option_closing && select_accepts(g)) {
    seat->option_row = (seat->option_row + row + 7) % 7;
    sfx(g, OTPV_ACT_SFX_MOVE);
  } else if (pressed & OTPV_BTN_CIRCLE) select_confirm(g, seat);
  else if ((pressed & OTPV_BTN_SELECT) && select_accepts(g)) {
    // The port's own shortcut for the first option row.
    seat->auto_play = !seat->auto_play;
    if (g->select_phase == 1) g->entry_auto_mode = seat->auto_play;
    sfx(g, OTPV_ACT_SFX_MOVE);
  }
}

static float move_towards(float v, float to, float step) {
  return v < to ? fminf(to, v + step) : fmaxf(to, v - step);
}

static void animate_select(OtpvGame* g, float dt_sec);

static void update_select(OtpvGame* g, float dt_sec, uint32_t pressed) {
  g->sel_ms += dt_sec * 1000.0;
  run_options(&g->seats[0], dt_sec);
  run_ura_flip(g, dt_sec);
#ifdef OTPV_ROOMS
  pressed = remote_select_update(g, room_select_update(g, dt_sec, pressed));
#endif
  if (g->search.open) {
    g->search.shown_sec += dt_sec;
    search_act(g, search_panel_input(&g->search, pressed));
  } else {
    // The servers' lists arrive while the wheel is up only when there were none yet.
    if (!g->online && !g->cover && select_accepts(g) && g->select_phase == 1 && !g->searching && !g->select_drawing &&
        !wheel_swiping(&g->wheel) && take_online_library(g)) {
      wheel_extend(&g->wheel, g->songs, g->folders, g->folder_count, g->sel_ms);
      g->table_folder = -1;
    }
    if (!g->cover && !wheel_swiping(&g->wheel) && show_bests(g)) g->table_folder = -1;
    select_input(g, pressed);
  }
  if (g->screen != OTPV_SCREEN_SELECT) return;
  // The curtain is made ready while the start voice speaks, so that nothing stops it on its way.
#ifdef OTPV_ROOMS
  if (g->room_select.on) {
    if (launch_round(g)) return;
    if (g->select_phase == 3 && !g->voice_playing) room_select_decided(g);
    animate_select(g, dt_sec);
    return;
  }
#endif
  if (g->select_phase == 3) {
    int more = load_curtain(g, 0);
    while (more > 0 && !g->voice_playing) more = load_curtain(g, 0);
    if (more || g->voice_playing) {
      animate_select(g, dt_sec);
      return;
    }
    g->loading_over_play = 0;
    open_loading(g, g->songs[g->sel_song].server != 0);
    return;
  }
  animate_select(g, dt_sec);
}

static const char* const COURSE_NAMES[5] = {N_("简单"), N_("普通"), N_("困难"), N_("魔王"), NC_("select", "里魔王")};
static int course_level(const OtpvCourseInfo* c) { return (int)fmax(1, fmin(11, round(c->level))); }
static const char* const URA_NAMES[2] = {N_("切换到里谱面"), N_("切换到表谱面")};

// SongJackets.Get: NULL while the song's picture is on its way, or when it has none.
static GfxTexture* song_cover(const OtpvSongEntry* s) {
  char path[300];
  if (!s->online_id[0]) return pictures_get(s->jacket, 288, 0);
  return online_cover(s, path, sizeof path) ? pictures_get(path, 288, 0) : NULL;
}

// SongFolder.Cover, OnlineManager.CoverSide: NULL without one, or until it is here. `more` is 0 while it is on its way.
static GfxTexture* folder_cover(const OtpvFolder* f, int* more) {
  char path[300];
  const int here = f->cover[0] ? online_folder_cover(f, path, sizeof path) : -1;
  GfxTexture* const picture = here > 0 ? pictures_get(path, 512, 0) : NULL;
  if (more) *more = here != 0;
  return picture;
}

// SongSelectScene.BackgroundFrame: ten strips stand behind thirteen kinds of board.
static int background_strip(int genre) { return genre < 10 ? genre : genre == 10 ? 1 : 9; }
static void strip_path(int strip, char path[64]) { snprintf(path, 64, "song_select/box/background/%d.png", strip); }

// The backdrops and the open boards' pictures are megabytes each and too many to be held together: those the
// wheel can come to next are read ahead, and a backdrop fades in once it is there.
static void read_ahead(OtpvGame* g) {
  static const char* const BOARD[] = {"song_select/box/folder_graphic/%d.png", "song_select/box/box_chara/%d.png"};
  const Wheel* w = &g->wheel;
  char path[80];
  if (g->strip_genre_at != w->genre_at) {
    const int strip = background_strip(w->genre);
    strip_path(strip, path);
    if (g->sel_ms - w->genre_at < 1000 && !skin_want(path)) {
      g->strip_late = 1;
      return;
    }
    g->strip_from = g->strip_late ? g->strip : background_strip(w->previous_genre);
    g->strip = strip;
    g->strip_at = g->strip_late ? g->sel_ms : w->genre_at;
    g->strip_genre_at = w->genre_at;
    g->strip_late = 0;
  }
  if (wheel_focus(w)->kind == WHEEL_SONG) {
    snprintf(path, sizeof path, "song_select/diff_select/difficulty_back/%d.png", wheel_focus(w)->genre);
    if (!skin_want(path)) return;
  }
  // On a folder the playlists' pictures around it are fetched, the nearest first.
  for (int k = 0, more = wheel_focus(w)->kind == WHEEL_FOLDER; more && k < 5 && k < w->count; ++k) {
    const int away = k & 1 ? (k + 1) / 2 : -k / 2;
    const WheelBoard* b = &w->boards[((w->focused + away) % w->count + w->count) % w->count];
    if (b->kind == WHEEL_FOLDER) folder_cover(&w->folders[b->folder], &more);
  }
  for (int away = 0; away <= 1; ++away)
    for (int side = away ? -1 : 1; side <= 1; side += 2) {
      const WheelBoard* b = &w->boards[((w->focused + side * away) % w->count + w->count) % w->count];
      if (b->kind == WHEEL_FOLDER || b->kind == WHEEL_SEARCH)
        for (int i = 0; i < 2; ++i) {
          snprintf(path, sizeof path, BOARD[i], i && b->genre > 9 ? 9 : b->genre);
          if (!skin_want(path)) return;
        }
      strip_path(background_strip(b->genre), path);
      if (!skin_want(path)) return;
      snprintf(path, sizeof path, "song_select/box/bar_genre/%d.png", b->genre);
      if ((b->kind == WHEEL_SONG || b->kind == WHEEL_FOLDER) && !skin_want(path)) return;
      for (int i = 0; b->kind == WHEEL_SONG && i < g->songs[b->song].num_courses; ++i) {
        const OtpvCourseInfo* c = &g->songs[b->song].courses[i];
        if (c->course_id < 0 || c->course_id > 4) continue;
        snprintf(path, sizeof path, "song_select/yellow_box/level_number/%d.png", c->course_id * 11 + course_level(c) - 1);
        if (!skin_want(path)) return;
      }
    }
  // What boards and the course panel show at times, one a frame in turn: drawn seldom, they are the first to
  // go for others.
  static const char* const PANEL[] = {
      "song_select/box/bar_random.png", "song_select/box/bar_genre_back.png", "song_select/box/bar_genre_overlay.png",
      "song_select/box/song_count_balloon.png", "game/lane/score_number.png", "song_select/yellow_box/branch_indicator.png",
      "song_select/yellow_box/frame_score/0.png", "song_select/yellow_box/frame_score/1.png",
      "song_select/yellow_box/frame_score/2.png", "song_select/yellow_box/frame_score/3.png",
      "song_select/yellow_box/frame_score/4.png", "song_select/yellow_box/star/0.png", "song_select/yellow_box/star/1.png",
      "song_select/yellow_box/star/2.png", "song_select/yellow_box/star/3.png", "song_select/yellow_box/star/4.png",
      "song_select/yellow_box/s_crown_clear.png", "song_select/diff_select/back_ja.png", "song_select/diff_select/option_ja.png",
      "song_select/diff_select/difficulty_bar/0.png", "song_select/diff_select/difficulty_bar/1.png",
      "song_select/diff_select/difficulty_bar/2.png", "song_select/diff_select/difficulty_bar/3.png",
      "song_select/diff_select/difficulty_bar/4.png", "song_select/diff_select/difficulty_crown/0.png",
      "song_select/diff_select/difficulty_crown/1.png", "song_select/diff_select/difficulty_crown/2.png",
      "song_select/diff_select/difficulty_crown/3.png", "song_select/diff_select/difficulty_star.png",
      "song_select/diff_select/ura_oni_plate.png", "song_select/diff_select/disable.png",
      "song_select/diff_select/1p_balloon.png", "song_select/diff_select/difficulty_select_bar.png",
      "song_select/diff_select/diff_tower_shadow/0.png", "song_select/diff_select/diff_tower_shadow/1.png",
      "song_select/diff_select/diff_tower_shadow/2.png", "song_select/diff_select/diff_tower_shadow/3.png",
      "song_select/diff_select/diff_tower_shadow/4.png"};
  const int panels = (int)(sizeof PANEL / sizeof PANEL[0]);
  if (skin_want(PANEL[g->panel_ahead % panels])) g->panel_ahead = (g->panel_ahead + 1) % panels;
}

// text_ahead of what sel_text_fit draws.
static int fit_ahead(float size, float max_w, int outline, const char* s) {
  const float w = sel_text_width(size, s);
  return text_ahead((w > max_w ? size * max_w / w : size) * 0.5f, outline, s);
}

// A folder board's words, as draw_folder_board has them.
static const char SEARCH_TITLE[] = N_("搜索／排序"), SEARCH_ABOUT[] = N_("Keyword · 难度 · 星级 · 全连 / 全良");
static const char RANDOM_TITLE[] = N_("随机选曲"), BACK_TITLE[] = NC_("board", "返回");

// `out` is 256 long.
static const char* random_title(const OtpvGame* g, const WheelBoard* b, char* out) {
#ifdef OTPV_ROOMS
  if (g->room_select.on) {
    snprintf(out, 256, "%s", room_select_random_line(b));
    return room_select_random_title(g, b);
  }
#endif
  snprintf(out, 256, tr("从这 %d 首里随机一首"), wheel_folder_songs(&g->wheel, b->folder));
  return tr(RANDOM_TITLE);
}

// The width of a board's title: whose pick it is stands beside it in a room's draw.
static float title_room(const OtpvGame* g, const WheelBoard* b) {
#ifdef OTPV_ROOMS
  if (room_select_pick(g, b)) return 600;
#endif
  (void)g, (void)b;
  return 860;
}

// Under a search board's title: what it searches, `scope` a source or -1.
static void search_line(const OtpvGame* g, int scope, char out[256]) {
  if (scope >= 0) snprintf(out, 256, "%s · %s", g->folders[scope].title, tr(SEARCH_ABOUT));
  else snprintf(out, 256, "%s", tr(SEARCH_ABOUT));
}

// Under a server's category: the server's title.
static const char* source_line(const Wheel* w, int folder) {
  int source = folder;
  while (w->folders[source].parent >= 0) source = w->folders[source].parent;
  return source && source != folder ? w->folders[source].title : NULL;
}

static int folder_ahead(const Wheel* w, int folder, int opens) {
  char text[160];
  int all = fit_ahead(42, 860, 1, w->folders[folder].title);
  if (!opens) return all;
  const char* line = source_line(w, folder);
  if (line) all &= fit_ahead(32, 790, 1, line);
  snprintf(text, sizeof text, tr("全 %d 曲"), wheel_folder_songs(w, folder));
  return all & fit_ahead(40, 780, 1, text);
}

// A board's texts closed, and with `opens` those that come as it opens.
static int board_ahead(const OtpvGame* g, const WheelBoard* b, int opens) {
  const Wheel* w = &g->wheel;
  char text[256];
  int all = 1;
  switch (b->kind) {
    case WHEEL_SONG: {
      const OtpvSongEntry* s = &g->songs[b->song];
      all &= fit_ahead(42, title_room(g, b), 1, s->title);
      if (!opens) break;
      all &= fit_ahead(24, 860, 1, visible_subtitle(s->subtitle));
      snprintf(text, sizeof text, tr("谱师：%s"), s->maker);
      if (s->maker[0]) all &= fit_ahead(40, 780, 1, text);
      break;
    }
    case WHEEL_FOLDER: return folder_ahead(w, b->folder, opens);
    case WHEEL_BACK: return fit_ahead(42, 860, 1, trc(BACK_TITLE));
    case WHEEL_RANDOM:
      all &= fit_ahead(42, title_room(g, b), 1, random_title(g, b, text));
      if (opens) all &= fit_ahead(32, 860, 1, text);
      break;
    case WHEEL_SEARCH:
      all &= fit_ahead(42, 860, 1, tr(SEARCH_TITLE));
      if (opens) search_line(g, b->folder >= 0 ? b->folder : g->searching ? g->search_scope : -1, text), all &= fit_ahead(32, 790, 1, text);
      break;
  }
  return all;
}

// The texts the wheel shows next: the boards' about the focus, those of the folder it may open, and the
// course panel's.
static void titles_ahead(OtpvGame* g) {
  const Wheel* w = &g->wheel;
  // A server's folders come later, and the wheel grows without the focus moving.
  const int in = w->change * (OTPV_MAX_FOLDERS + 1) + w->folder_count;
  if (g->titled == w->focused && g->titled_in == in) return;
  const WheelBoard* focus = wheel_focus(w);
  int all = 1;
  if (focus->kind == WHEEL_SONG) {
    all &= fit_ahead(48, 1000, 1, g->songs[focus->song].title);
    all &= fit_ahead(30, 1000, 1, visible_subtitle(g->songs[focus->song].subtitle));
  }
  for (int away = 0; away <= 9; ++away)
    for (int side = away ? -1 : 1; side <= 1; side += 2)
      all &= board_ahead(g, &w->boards[((w->focused + side * away) % w->count + w->count) % w->count], away < 2);
  if (focus->kind == WHEEL_FOLDER) {
    // Opening it: its search and back boards, the folders in it, then its songs; the focus on the first.
    int left = 9, first = 1;
    all &= fit_ahead(42, 860, 1, trc(BACK_TITLE)) & fit_ahead(42, 860, 1, tr(RANDOM_TITLE)) & fit_ahead(42, 860, 1, tr(SEARCH_TITLE));
    for (int f = 0; f < w->folder_count && left > 0; ++f)
      if (w->folders[f].parent == focus->folder) all &= folder_ahead(w, f, first), first = 0, --left;
    const OtpvFolder* folder = &w->folders[focus->folder];
    for (int i = 0; i < folder->song_count && left > 0; ++i, --left, first = 0) {
      const WheelBoard song = {.kind = WHEEL_SONG, .song = folder->songs[i]};
      all &= board_ahead(g, &song, first);
    }
  }
  for (int id = 0; id <= 4; ++id) {
    all &= fit_ahead(34, 174, 1, trc(COURSE_NAMES[id]));
    all &= fit_ahead(18, 84, 1, trc(COURSE_NAMES[id]));
  }
  all &= fit_ahead(29, 211.6f, 1, tr(URA_NAMES[0])) & fit_ahead(29, 211.6f, 1, tr(URA_NAMES[1]));
  if (!all) return;
  g->titled = w->focused;
  g->titled_in = in;
}

static void animate_select(OtpvGame* g, float dt_sec) {
  if (wheel_swipe(&g->wheel, g->sel_ms)) sfx(g, OTPV_ACT_SFX_MOVE);
  wheel_update(&g->wheel, g->sel_ms);
  if (g->wheel.count) {
    read_ahead(g);
    titles_ahead(g);
  }

  // SongJacketView: the picture of a song whose board has opened, fading out before the next.
  const WheelBoard* focus = wheel_focus(&g->wheel);
  int song = focus->kind == WHEEL_SONG ? focus->song : -1;
  // SongPreview: starts once the board has opened while browsing, and stops as the focus moves or a swipe
  // takes the wheel.
  const int opened = song >= 0 && wheel_song_opened(&g->wheel, g->sel_ms);
  if (song != g->preview_of || g->wheel.swipe.layout) g->preview_of = -1;
  if (g->select_phase == 1 && opened && !g->wheel.swipe.layout && song != g->preview_of) {
    g->preview_of = song;
  }
  if (song != g->jacket_song && !opened) song = -1;
#ifdef OTPV_ROOMS
  if (g->room_select.on) song = -1;  // the members stand there
#endif
  g->jacket_song = song;
  if (song >= 0 && !song_cover(&g->songs[song])) song = -1;
  const float step = dt_sec / VIEW_FADE_SEC;
  int same = song >= 0 && g->jacket_shown == song;
  g->jacket_alpha = move_towards(g->jacket_alpha, same ? 1.0f : 0.0f, step);
  if (g->jacket_alpha <= 0 && !same) g->jacket_shown = song;
  // ScoreTableView: the counts of the folder the player is in, gone while the options are open.
  int folder = wheel_current_folder(&g->wheel);
  if (folder < 0) folder = OTPV_MAX_FOLDERS;
  if (g->seats[0].option_open) folder = -1;
#ifdef OTPV_ROOMS
  if (g->room_select.drawing || g->room_select.courses) folder = -1;
#endif
  same = folder >= 0 && g->table_folder == folder;
  g->table_alpha = move_towards(g->table_alpha, same ? 1.0f : 0.0f, step);
  if (g->table_alpha <= 0 && !same) {
    g->table_folder = folder;
    const int was = work_on(WORK_LISTS);
    if (folder >= 0) count_scores(g, folder);
    work_on(was);
  }
  // SongBestScoreView
  song = focus->kind == WHEEL_SONG ? focus->song : -1;
  if (song != g->best_song) {
    g->best_song = song;
    g->best_since = g->sel_ms;
  }
}

// 3D Don (DonLaneDriver.Update): BPM/beat drive the motion, the gauge/gogo/clear/miss states
// pick it. The beat is PlaySession.BeatAt.
static void drive_play_don(OtpvGame* g, OtpvSeat* seat) {
  if (!seat->has_chart) return;
  // Until the song's clock starts there is no beat, and the motion runs at Chara3D's own 100.
  const double don_beat = g->song_running ? branch_beat_at(&seat->chart, g->song_ms) : -1e18;
  const double clear_points = (double)clear_cells(g, seat) * 200.0;
  const double gogo_in = g->song_running ? branch_gogo_changes_in(&seat->chart, g->song_ms) : -1.0;
  don_of(g, seat);
  don3d_expect_gogo(gogo_in < 0.0 ? -1.0 : gogo_in / g->song_rate);
  don3d_drive(g->real_ms, g->song_running ? seat->cur_bpm : 100.0, don_beat, seat->gogo_active, seat->gauge >= 10000.0,
              seat->gauge >= clear_points, seat->miss_streak,
              (seat->is_balloon_active || seat->balloon_pop_timer > 0.0f) ? 1 : 0,
              (g->kusudama_active && !g->kusudama_popped) ? 1 : 0);
  don_done();
}
static void drive_play_dons(OtpvGame* g) {
  for (int i = 0; i < seat_count(g); ++i) drive_play_don(g, &g->seats[i]);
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
  OtpvSeat* const seat = &g->seats[0];
  const int scene = g->screen == OTPV_SCREEN_ENTRY ? (g->entry_joined ? OTPV_DON_ENTRY : g->login.open ? OTPV_DON_LOGIN : OTPV_DON_NONE)
                  : (g->screen == OTPV_SCREEN_ROOM || g->screen == OTPV_SCREEN_REMOTE) && g->login.open ? OTPV_DON_LOGIN
#ifdef OTPV_ROOMS
                  : remote_dons(g) ? OTPV_DON_REMOTE
#endif
                  : g->screen == OTPV_SCREEN_SELECT ||
                            (g->screen == OTPV_SCREEN_LOADING && g->loading_timer < CURTAIN_SEC && !g->loading_over_play && !g->loading_over_ghost)
                      ? OTPV_DON_SELECT
                  : g->screen == OTPV_SCREEN_DAN_SELECT || (g->screen == OTPV_SCREEN_DAN_LOADING && !g->dan->load_closed && !g->dan->load_over_play)
                      ? OTPV_DON_DAN_SELECT
                  : g->screen == OTPV_SCREEN_DAN_RESULT
                      ? (g->dan->result.celebrated_at >= 0 && g->dan->result_started ? OTPV_DON_DAN_PASSED : OTPV_DON_DAN_RESULT)
                  : g->screen == OTPV_SCREEN_PLAY || (g->screen == OTPV_SCREEN_LOADING && g->loading_over_play) ||
                            (g->screen == OTPV_SCREEN_DAN_LOADING && !g->dan->load_closed)
                      ? OTPV_DON_PLAY  // start_song resets it
                  : g->screen == OTPV_SCREEN_RESULT ? OTPV_DON_RESULT
                                                    : OTPV_DON_NONE;
  if (g->login.open) login_stills(&g->login, g->settings.chara_3d);
  else don3d_stills_over();
#ifdef OTPV_ROOMS
  if (scene == OTPV_DON_REMOTE) {
    const int anew = scene != g->don_scene;
    g->don_scene = scene;
    g->don_ms = anew ? 0.0 : g->don_ms + dt_sec * 1000.0;
    remote_dons_update(g, anew, dt_sec);
    return;
  }
#endif
  if (scene != g->don_scene) {
    g->don_scene = scene;
    g->don_ms = 0.0;
    seat->don_option_open = seat->don_result_miss = 0;
    if (scene == OTPV_DON_LOGIN) {
      don3d_place_still();
    } else if (scene == OTPV_DON_ENTRY) {
      don3d_place(215.0f, 910.0f, 1.0f, DON_ANIM_ENTRY_IN);  // EntryDons.Seat1P
    } else if (scene == OTPV_DON_SELECT) {
      don3d_place(225.0f, 925.0f, 1.0f, DON_ANIM_SELECT_LOOP);  // DonStage.SongSelect1P
    } else if (scene == OTPV_DON_DAN_SELECT) {
      don3d_place(225.0f, 925.0f, 1.0f, DON_ANIM_NORMAL);
    } else if (scene == OTPV_DON_DAN_RESULT) {
      don3d_place(187.0f, 934.0f, 1.0f, DON_ANIM_NORMAL);  // DonStage.DanResult
    } else if (scene == OTPV_DON_DAN_PASSED) {
      don3d_place(927.0f, 923.0f, 1.0f, DON_ANIM_FULL_COMBO);  // DanResultScene.CelebrationDon
    } else if (scene == OTPV_DON_RESULT) {
      for (int b = 0; b < board_count(g); ++b) {
        OtpvSeat* const of = &g->seats[b];
        don_of(g, of);
        don3d_place(on_right(g, of) ? 1682.0f : 238.0f, 919.0f, 0.865f, DON_ANIM_NORMAL);  // DonStage.Result2P, Result, ResultScale
        if (on_right(g, of)) don3d_mirror();
        if (!of->res_clear) don3d_set_anim(DON_ANIM_MISS_NORMAL);
        of->don_result_miss = 0;
      }
      don_done();
    }
  } else {
    g->don_ms += dt_sec * 1000.0;
  }
  if (scene == OTPV_DON_NONE || scene == OTPV_DON_LOGIN || scene == OTPV_DON_PLAY) return;
  if (scene == OTPV_DON_ENTRY) {
    // DonEntrance.Leap: from the login panel's pedestal, across evenly, up and over, in 520 ms; whoever was
    // not on one rises from below.
    if (g->entry_leaps) {
      const float u = fminf(1.0f, (float)(g->don_ms / 520.0));
      don3d_scale(g->entry_leap[2] + (1.0f - g->entry_leap[2]) * u);
      don3d_move(g->entry_leap[0] + (215.0f - g->entry_leap[0]) * u,
                 g->entry_leap[1] + (910.0f - g->entry_leap[1]) * u - 960.0f * u * (1.0f - u));
    } else {
      don3d_move(215.0f, 910.0f + entry_don_drop(g->don_ms));
    }
  } else if (scene == OTPV_DON_SELECT) {
    const int open = seat->option_open && !seat->option_closing;
    if (open != seat->don_option_open) {
      seat->don_option_open = open;
      if (open) don3d_set_anim(DON_ANIM_SELECT_PANEL_UP);
      else if (seat->don_option_down) don3d_set_anim(DON_ANIM_SELECT_PANEL_DOWN);
    }
  } else if (scene == OTPV_DON_RESULT) {
    for (int b = 0; b < board_count(g); ++b) {
      OtpvSeat* const of = &g->seats[b];
      don_of(g, of);
      if (!of->res_clear && !of->don_result_miss && of->res_seq.rows_landed >= RESULT_ROWS) {
        // ResultBoard.DrawDon: a failed gauge sulks once the five rows have landed
        of->don_result_miss = 1;
        don3d_set_anim(DON_ANIM_MISS6);
      }
      don3d_update(g->don_ms);
    }
    don_done();
    return;
  }
  don3d_update(g->don_ms);
}

// ---------------------------------------------------------------- Result (ResultScene.cs)
// How far the clear backdrop has come in.
static float result_clear(const OtpvGame* g, const OtpvSeat* seat) {
  if (seat->res_success_at < 0) return 0.0f;
  return lumen_sample(&otpv_success_a, OTPV_SUCCESS_START + (float)((g->res_ms - seat->res_success_at) * 0.06), 1);
}

// PlayResult.Message: 0 miss, 1 near, 2 success, 3 perfect
static int result_message(const OtpvSeat* seat) {
  return seat->res_seq.full ? 3 : seat->res_clear ? 2 : seat->gauge > 3000.0 ? 1 : 0;
}

// ResultScene.PlayCue
static void play_result_cues(OtpvGame* g, OtpvSeat* seat, unsigned cues) {
  const int voice = on_right(g, seat) ? OTPV_ACT_SFX_VOICE_HIGH_SCORE_2P : OTPV_ACT_SFX_VOICE_HIGH_SCORE;
  // Two boards count at once on the one loop: it stops when the last one lands.
  if ((cues & RESULT_CUE_LOOP_START) && !g->res_loops++) sfx(g, OTPV_ACT_SFX_COUNT_LOOP);
  if ((cues & RESULT_CUE_LOOP_STOP) && --g->res_loops <= 0) {
    g->res_loops = 0;
    sfx(g, OTPV_ACT_STOP_COUNT_LOOP);
  }
  if (cues & RESULT_CUE_SOUL) sfx(g, OTPV_ACT_SFX_ACHIEVE_SOUL);
  if (cues & RESULT_CUE_ROW) sfx(g, OTPV_ACT_SFX_COUNT_STOP);
  if (cues & RESULT_CUE_SCORE) sfx(g, OTPV_ACT_SFX_DON_BIG);
  if (cues & RESULT_CUE_HIGH_SCORE) sfx(g, (OtpvActionType)voice);
  if (cues & RESULT_CUE_RANK) sfx(g, OTPV_ACT_SFX_SCORE_RANK);
  if (cues & RESULT_CUE_CROWN) {
    sfx(g, seat->res_crown == 3   ? OTPV_ACT_SFX_CROWN_DFC
           : seat->res_crown == 2 ? OTPV_ACT_SFX_CROWN_FC
                               : OTPV_ACT_SFX_CROWN_CLEAR);
    if (seat->res_crown >= 2) sfx(g, (OtpvActionType)(voice + 1));
  }
  if (cues & RESULT_CUE_MESSAGE)
    sfx(g, (OtpvActionType)(voice + 2 + result_message(seat)));
  if (cues & RESULT_CUE_SUCCESS) {
    seat->res_success_at = g->res_ms;
    sfx(g, OTPV_ACT_SFX_ATMOS_CLEAR);
  }
}

// ResultScene.RevealEnded: once every board's has.
static int reveal_ended(const OtpvGame* g) {
  for (int b = 0; b < board_count(g); ++b)
    if (!g->seats[b].res_seq.message_done) return 0;
  return 1;
}

// ResultScene.SkipAll
static int skip_result(OtpvGame* g) {
  int skipped = 0;
  for (int b = 0; b < board_count(g); ++b) {
    OtpvSeat* const seat = &g->seats[board_seat(g, b)];
    if (!result_seq_skip(&seat->res_seq)) continue;
    play_result_cues(g, seat, result_seq_update(&seat->res_seq, seat->res_seq.now));
    skipped = 1;
  }
  if (!skipped) return 0;
  g->res_loops = 0;
  sfx(g, OTPV_ACT_STOP_COUNT_LOOP);
  return 1;
}

#define BOARD_APART 956  // ScorePage2P from ScorePage
static const int PAGER_X[2] = {562, 1400}, PAGER_Y[2] = {1027, 1039};  // ResultNavigation, ResultNavigation2P

// The question comes up under the finger or the button that wanted to leave, and an answer goes to the server: one
// that was on its way already is none.
#define RATING_GUARD_MS 450.0
static int rating_listens(const OtpvGame* g, double since) { return since - g->rating_at >= RATING_GUARD_MS; }

// ResultScene.AskRating: a record on an online chart its player has not voted on is asked about, once. 1: it is now.
int ask_rating(OtpvGame* g) {
  if (!g->rating_due || online_my_vote() != 0) return 0;
  g->rating_due = 0;
  rating_open(&g->rating, song_played(g)->title);
  g->rating_at = g->res_ms;
  return 1;
}

static void leave_result(OtpvGame* g) {
  sfx(g, OTPV_ACT_SFX_OK);
#ifdef OTPV_ROOMS
  if (remote_result_back(g)) return;
#endif
  if (ask_rating(g)) return;
  if (g->second && g->second->seen) g->second->seen(g->second->of, g);
  switch_scene(g, way_back(g));
}

static void result_rated(OtpvGame* g, int vote) {
  if (vote == RATING_NONE) return;
  g->rating.open = 0;
  if (vote) online_vote(song_played(g), vote);
#ifdef OTPV_ROOMS
  if (remote_result_rated(g)) return;
#endif
  leave_result(g);
}

// ResultAnalysisView: one of the two suggestions goes into the settings, on the details page at rest.
static void apply_calibration(OtpvGame* g, OtpvSeat* seat, int which) {
  if (g->cover || seat->res_page != 1 || seat->res_page_t < 1.0f || !calibration_can_apply(&seat->calibration, &g->settings, which))
    return;
  sfx(g, OTPV_ACT_SFX_OK);
  seat->calibration_failed[!which] = 0;
  seat->calibration_failed[which] =
      !calibration_apply(&seat->calibration, &g->settings, which, g->settings_path[0] ? g->settings_path : NULL);
}

// A don lands the whole reveal, and leaves once it is over.
static void result_don(OtpvGame* g) {
  if (g->cover || g->seats[0].res_seq.now < RESULT_FADE_END_MS) return;
  if (!reveal_ended(g)) {
    if (!skip_result(g)) return;
    sfx(g, OTPV_ACT_SFX_OK);
    sfx(g, OTPV_ACT_SFX_DON_BIG);
  } else {
    leave_result(g);
  }
}

// ShowPage: the first turn lands the reveal too.
static void result_page(OtpvGame* g, OtpvSeat* seat, int page, int direction) {
  if (g->cover || seat->res_seq.now < RESULT_FADE_END_MS || seat->res_page_t < 1.0f || seat->res_page == page) return;
  if (!reveal_ended(g) && !skip_result(g)) return;
  seat->res_page = page;
  seat->res_page_dir = direction;
  seat->res_page_t = 0.0f;
}

static void run_rating(OtpvGame* g, uint32_t pressed) {
  int moved = 0;
  if (!rating_listens(g, g->res_ms)) pressed &= ~(uint32_t)(OTPV_BTN_CIRCLE | OTPV_BTN_CROSS | OTPV_BTN_START);
  const int vote = rating_input(&g->rating, pressed, &moved);
  if (moved) sfx(g, OTPV_ACT_SFX_MOVE);
  result_rated(g, vote);
}

// ResultScene.HandleInput: a battle has one player, whose ka turns both boards' pages together.
static void turn_pages(OtpvGame* g, int direction) {
  for (int b = 0; b < board_count(g); ++b) result_page(g, &g->seats[b], !g->seats[b].res_page, direction);
}

static void update_result(OtpvGame* g, float dt_sec, uint32_t pressed) {
  OtpvSeat* const seat = &g->seats[0];
  g->res_ms += dt_sec * 1000.0;
#ifdef OTPV_ROOMS
  if (remote_result_up(g)) {  // the own result is counted out when it is asked for
    if (g->rating.open) run_rating(g, pressed);
    if (remote_result_up(g)) remote_result_update(g, dt_sec, pressed);
    return;
  }
#endif
  for (int b = 0; b < board_count(g); ++b) {
    OtpvSeat* const of = &g->seats[b];
    if (of->res_page_t < 1.0f) of->res_page_t = fminf(1.0f, of->res_page_t + dt_sec / 0.16f);
    if (g->res_fuji_at < 0 && result_clear(g, of) > 0) g->res_fuji_at = g->res_ms;
  }
  if (g->res_reveal_at < 0) {  // once the cover has opened
    if (g->cover) return;
    g->res_reveal_at = g->res_ms;
  }
  const double now = g->res_ms - g->res_reveal_at;
  g->end_timer = now / 1000.0;
  for (int b = 0; b < board_count(g); ++b) {
    OtpvSeat* const of = &g->seats[board_seat(g, b)];
    play_result_cues(g, of, result_seq_update(&of->res_seq, now));
  }
  if (g->rating.open) {
    run_rating(g, pressed);
    return;
  }
  if (pressed & OTPV_BTN_TRI) apply_calibration(g, seat, CALIBRATE_AUDIO);
  else if (pressed & OTPV_BTN_SQUARE) apply_calibration(g, seat, CALIBRATE_JUDGE);
  else if (pressed & (OTPV_BTN_RIGHT | OTPV_BTN_R)) turn_pages(g, 1);
  else if (pressed & (OTPV_BTN_LEFT | OTPV_BTN_L)) turn_pages(g, -1);
  else if (pressed & (OTPV_BTN_CIRCLE | OTPV_BTN_CROSS | OTPV_BTN_START)) result_don(g);
}

// ---------------------------------------------------------------- Entry
#define ENTRY_CLOUD_MS 1233.0  // EntryFlow.CloudGateMs: the mode list waits for the join
#define ENTRY_FADE_MS 160.0    // EntryFlow.BoardFadeMs
#define ENTRY_SLIDE_MS 150.0   // EntryModeList.SlideFrames

// EntryModeList.Slot: a board's place, `rel` slots below the open one.
static void entry_slot(int rel, float out[2]) {
  const float n = (float)(abs(rel) - 1), sign = rel < 0 ? -1.0f : 1.0f;
  out[0] = rel ? sign * (50.0f + 40.0f * n) : 0.0f;
  out[1] = rel ? sign * (305.0f + 191.0f * n) : 0.0f;
}

static void entry_board_at(const OtpvGame* g, int i, float out[2]) {
  const double p = (g->entry_ms - g->entry_board[i].slide_at) / ENTRY_SLIDE_MS;
  const float t = p < 0 ? 0.0f : p > 1 ? 1.0f : (float)p;
  for (int k = 0; k < 2; ++k)
    out[k] = g->entry_board[i].from[k] + (g->entry_board[i].to[k] - g->entry_board[i].from[k]) * t;
}

static int entry_ready(const OtpvGame* g) {
  return g->entry_joined && g->entry_ms - g->entry_joined_at > ENTRY_CLOUD_MS;
}

static int entry_focused(const OtpvGame* g) { return g->entry_boards[g->entry_focus]; }

// SceneSwitcher.Reload: Entry anew, when it is to have other boards than it was made with.
static void renew_boards(OtpvGame* g) {
  if (modes_shown(&g->settings) != g->entry_modes) switch_scene(g, OTPV_SCREEN_ENTRY);
}

static void take_player(OtpvGame* g) {  // whoever the panel has seated
  OnlineAccount who;
  g->player_name[0] = 0;
  if (online_current(&who)) snprintf(g->player_name, sizeof g->player_name, "%s", who.nickname);
  login_close(&g->login);
}

static void entry_join(OtpvGame* g) {
  g->entry_leaps = g->login.open &&
                   login_leaves_ring(&g->login, &g->entry_leap[0], &g->entry_leap[1], &g->entry_leap[2]);
  take_player(g);
  g->entry_joined = 1;
  g->entry_joined_at = g->entry_ms;
  g->voice_playing = 1;  // until the caller says otherwise
  sfx(g, OTPV_ACT_SFX_ENTRY_START);
}

// DonDownloads.For: what the player's Don wears, once that changes.
static void take_don(OtpvGame* g) {
#ifdef OTPV_ROOMS
  // DonLooks.For(seat, side): what the account has not chosen is the side's that a remote room has the player on.
  static const DonDress FIRST = {.look = DON_LOOK_DEFAULT}, SECOND = {.look = DON_LOOK_SECOND};
  const int side = remote_side(g), moved = side != g->remote.don_side;
  g->remote.don_side = side;
  if (!online_don(&g->remote.own_don, &g->don_version) && !moved) return;
  const DonDress* const own = g->don_version ? &g->remote.own_don : &FIRST;
  don3d_wear(side && don_look_same(&own->look, &FIRST.look) ? &SECOND : own);
#else
  DonDress dress;
  if (online_don(&dress, &g->don_version)) don3d_wear(&dress);
#endif
}

static void login_act(OtpvGame* g, LoginAct act) {
  if (act == LOGIN_KA || act == LOGIN_CLOSED) sfx(g, OTPV_ACT_SFX_MOVE);  // LoginPanel.Back: no don
  else if (act == LOGIN_DON || act == LOGIN_GUEST_JOINED) sfx(g, OTPV_ACT_SFX_OK);
  take_don(g);
  if (act == LOGIN_JOINED && !don3d_dressed()) return;  // asked again with the next frame: it leaves the pedestal in its look
#ifdef OTPV_ROOMS
  if (g->screen == OTPV_SCREEN_ROOM || g->screen == OTPV_SCREEN_REMOTE) {
    const int joined = act == LOGIN_JOINED || act == LOGIN_GUEST_JOINED;
    if (!joined && act != LOGIN_CLOSED) return;
    if (joined) take_player(g);
    if (g->screen == OTPV_SCREEN_REMOTE) remote_scene_signed_in(g, joined);
    else room_screen_signed_in(&g->room, joined);
    return;
  }
#endif
  if (act == LOGIN_JOINED || act == LOGIN_GUEST_JOINED) entry_join(g);
}

static void save_waiting(void* arg) {
  (void)arg;
  OtpvSettings settings;
  char path[sizeof s_save.path];
  pthread_mutex_lock(&s_save.lock);
  const int waits = s_save.waits;
  s_save.waits = 0;
  settings = s_save.settings;
  memcpy(path, s_save.path, sizeof path);
  pthread_mutex_unlock(&s_save.lock);
  if (waits && !settings_save(&settings, path[0] ? path : NULL)) __atomic_store_n(&s_save.failed, 1, __ATOMIC_RELEASE);
}
static void save_settings(const OtpvGame* g) {
  pthread_mutex_lock(&s_save.lock);
  const int waits = s_save.waits;
  s_save.waits = 1;
  s_save.settings = g->settings;
  snprintf(s_save.path, sizeof s_save.path, "%s", g->settings_path);
  pthread_mutex_unlock(&s_save.lock);
  if (!waits) pictures_run(save_waiting, NULL);
}
static void tell_unsaved(OtpvGame* g) {
  if (__atomic_exchange_n(&s_save.failed, 0, __ATOMIC_ACQUIRE))
    snprintf(g->overlay.status, sizeof g->overlay.status, "%s", tr("设置没有保存，请检查存储卡。"));
}

static void settings_act(OtpvGame* g, int done) {
  if (done & (SETTINGS_CHANGED | SETTINGS_CLOSED)) {
    save_settings(g);
    tell_unsaved(g);
    online_set_line(g->settings.server_line);
  }
  // SettingsOverlay.Preview: the group's own sound, at the volume just set
  if (done & SETTINGS_DRUM) sfx(g, OTPV_ACT_SFX_DON);
  else if (done & SETTINGS_SPEECH) sfx(g, OTPV_ACT_SFX_ENTRY_SELECT);
  else if (done & SETTINGS_KA) sfx(g, OTPV_ACT_SFX_MOVE);
  else if (done & SETTINGS_DON) sfx(g, OTPV_ACT_SFX_OK);
  if (done & SETTINGS_CLOSED) renew_boards(g);  // SettingsOverlay.Dismiss
}

static void entry_don(OtpvGame* g) {
  if (!g->entry_joined) {
    if (g->entry_ms < 120.0) return;  // EntryFlow.SideInputLockMs
    sfx(g, OTPV_ACT_SFX_OK);
    if (online_enabled()) login_open(&g->login);  // EntryScene.Don: who plays is asked first
    else entry_join(g);
  } else if (entry_ready(g) && g->entry_selected_at < 0) {
    sfx(g, OTPV_ACT_SFX_OK);
    if (entry_focused(g) == ENTRY_SETTINGS) settings_overlay_open(&g->overlay, &g->settings);
    else g->entry_selected_at = g->entry_ms;
  }
}

static void entry_ka(OtpvGame* g, int direction) {
  if (!entry_ready(g) || g->entry_selected_at >= 0) return;
  sfx(g, OTPV_ACT_SFX_MOVE);  // at either end of the list too
  const int left = g->entry_focus, mode = left + direction;
  if (mode < 0 || mode >= g->entry_board_count) return;
  g->entry_focus = mode;
  for (int i = 0; i < g->entry_board_count; ++i) {
    float at[2];
    entry_board_at(g, i, at);
    memcpy(g->entry_board[i].from, at, sizeof at);
    entry_slot(i - mode, g->entry_board[i].to);
    g->entry_board[i].slide_at = g->entry_ms;
    if (i != mode && i != left) continue;
    g->entry_board[i].opening = i == mode;  // once the slide is over
    g->entry_board[i].open_at = g->entry_ms + (i == mode ? ENTRY_SLIDE_MS : 0.0);
  }
}

static void close_page_card(OtpvGame* g) {
  page_card_close(&g->page_card);
  sfx(g, OTPV_ACT_SFX_MOVE);
  renew_boards(g);  // what the star button did, once its page has been read
}

static void update_entry(OtpvGame* g, float dt_sec, uint32_t pressed) {
  if (!g->entry_asked && online_enabled()) {  // the network may come up after the first Entry
    g->entry_asked = 1;
    online_ask_stars();
  }
  g->entry_ms += dt_sec * 1000.0;
  if (entry_ready(g) && g->entry_shown_at < 0) {
    g->entry_shown_at = g->entry_ms;
    for (int i = 0; i < g->entry_board_count; ++i) {
      entry_slot(i - g->entry_focus, g->entry_board[i].to);
      memcpy(g->entry_board[i].from, g->entry_board[i].to, sizeof g->entry_board[i].to);
      g->entry_board[i].opening = i == g->entry_focus;
      g->entry_board[i].slide_at = g->entry_board[i].open_at = -1e9;
    }
  }
  tell_unsaved(g);
  settings_overlay_update(&g->overlay, &g->settings, dt_sec);
  page_card_update(&g->page_card, dt_sec);
  if (g->page_card.open) {
    if (pressed & (OTPV_BTN_CIRCLE | OTPV_BTN_CROSS | OTPV_BTN_START)) close_page_card(g);
    return;
  }
  if (g->login.open) {
    login_act(g, login_input(&g->login, pressed));
    if (g->login.open) login_act(g, login_update(&g->login, dt_sec));
    return;
  }
  if (g->overlay.open) {
    settings_act(g, settings_overlay_input(&g->overlay, &g->settings, pressed, g->menu_held, dt_sec));
    return;
  }
  if (pressed & (OTPV_BTN_CIRCLE | OTPV_BTN_START)) entry_don(g);
  else if ((pressed & OTPV_BTN_CROSS) && !g->entry_joined) entry_don(g);
  else if ((pressed & OTPV_BTN_CROSS) && g->entry_selected_at < 0) enter_entry(g);  // the port's own
  else if (pressed & (OTPV_BTN_LEFT | OTPV_BTN_UP | OTPV_BTN_L)) entry_ka(g, -1);
  else if (pressed & (OTPV_BTN_RIGHT | OTPV_BTN_DOWN | OTPV_BTN_R)) entry_ka(g, 1);
  if (entry_ready(g) && !g->entry_announced && !g->voice_playing) {
    g->entry_announced = 1;
    sfx(g, OTPV_ACT_SFX_ENTRY_SELECT);
  }
  if (g->entry_selected_at >= 0 && g->entry_ms - g->entry_selected_at >= ENTRY_FADE_MS) {
    const int board = entry_focused(g);
    g->seats[0].auto_play = g->entry_auto_mode = board == ENTRY_AUTO;
    g->practice_mode = board == ENTRY_PRACTICE;
    g->practice.has_entry = 0;
    switch_scene(g, board == ENTRY_DAN      ? OTPV_SCREEN_DAN_SELECT
                    : board == ENTRY_GHOST  ? OTPV_SCREEN_GHOST_SELECT
#ifdef OTPV_ROOMS
                    : board == ENTRY_MULTI  ? OTPV_SCREEN_ROOM
#endif
                    : board == ENTRY_REMOTE ? (OtpvScreen)REMOTE_TWO_PLAYER_SCREEN
                    : board == ENTRY_WORLD  ? (OtpvScreen)WORLD_MODE_SCREEN : OTPV_SCREEN_SELECT);
  }
}

// ---------------------------------------------------------------- Play's views
// Down to zero, never past it.
static void run_down(float* timer, float sec) { *timer = fmaxf(0.0f, *timer - sec); }

// What was hit goes on: `chart_sec` of the chart's clock, which stands in the pause menu, and `real_sec`
// for what PlayerLane.ShowVisuals samples on the frame's (the judgment, the combo's jump, the drum).
static void run_lane_effects(OtpvSeat* seat, float chart_sec, float real_sec) {
  run_down(&seat->flash_l_don, real_sec);
  run_down(&seat->flash_r_don, real_sec);
  run_down(&seat->flash_l_ka, real_sec);
  run_down(&seat->flash_r_ka, real_sec);
  run_down(&seat->judge_timer, real_sec);
  run_down(&seat->combo_pop, real_sec);
  run_down(&seat->ring_timer, chart_sec);
  run_down(&seat->roll_counter_timer, chart_sec);
  run_down(&seat->hit_timer, chart_sec);
  run_down(&seat->combo_announce_timer, chart_sec);
  run_down(&seat->balloon_pop_timer, chart_sec);
  run_down(&seat->balloon_timer, chart_sec);
  if (seat->gauge >= 10000) seat->full_gauge_sec += chart_sec;
  run_down(&seat->landed_timer, chart_sec);
  for (int i=0; i<FLY_COUNT(seat); ++i) {
    OtpvFlyNote* f = &seat->fly_notes[(seat->fly_next+i)%FLY_COUNT(seat)];
    if (!f->active) continue;
    f->age += chart_sec;
    if (f->age >= ARC_SECONDS) {
      f->active = 0;
      seat->landed_kind = f->kind;
      seat->landed_timer = .383f - (f->age-ARC_SECONDS);
    }
  }
}

// PlayScene.UpdatePlayVisuals, after the frame's judgments.
static void show_play_visuals(OtpvGame* g, OtpvSeat* seat) {
  // GogoView goes by the time since the last #GOGOSTART; its fireworks outlast an early #GOGOEND.
  double start_ms;
  seat->gogo_active = branch_gogo_at(&seat->chart, g->song_ms, &start_ms);
  seat->gogo_timer = (float)((g->song_ms - start_ms) * 0.001);
  seat->prev_gogo = seat->gogo_active;
  seat->cur_bpm = branch_bpm_at(&seat->chart, g->song_ms);
  drive_play_don(g, seat);
  drive_branch_lane(g, seat);
}

static float towards(float v, float target, float step) {
  return v < target ? fminf(target, v + step) : fmaxf(target, v - step);
}

// StageBandView.Update: the bands run on the frame's clock, under the pause menu too. In 0.25 s they turn to
// the clear clips and back (SoulGauge.IsClear is not latched), and as fast the header darkens in a streak of
// PlayerLane.MissStreakDark misses.
#define SHADE_SPAN 0.45f
static void show_stage_state(OtpvGame* g, OtpvSeat* seat, float dt_sec) {
  const float step = dt_sec / 0.25f;
  seat->stage_clear_alpha = towards(seat->stage_clear_alpha, seat->gauge >= clear_cells(g, seat) * 200.0 ? 1.0f : 0.0f, step);
  seat->stage_shade = towards(seat->stage_shade, seat->miss_streak >= 6 ? 0.55f : 1.0f, step * SHADE_SPAN);
}

// PlaySession.PracticeAt: what an attempt from `ms` on, or the paused lane's preview there, plays.
static void practice_session(OtpvGame* g, double ms) {
  OtpvSeat* const seat = &g->seats[0];
  for (int i = 0; i < seat->chart.note_count; ++i) {
    OtpvNote* n = &seat->chart.notes[i];
    n->skipped = (note_is_long(n) ? n->end_ms : n->time_ms) < ms - 1e-4;
    n->state = n->skipped ? 4 : 0;
    n->missed = n->skipped && !note_is_long(n);  // they still scroll out
    n->roll_hits = n->timed = 0;
  }
  branch_force(&seat->branch, &seat->chart, g->practice.route, ms);
  seat->kadon_waiting = -1;
  g->practice.start_ms = ms;
  g->song_rate = g->practice.at.speed / 10.0;
  place_branch_lane(seat, ms);
}

static void practice_bars(OtpvGame* g) {
  OtpvSeat* const seat = &g->seats[0];
  double* times = (double*)malloc(sizeof(double) * (size_t)(seat->chart.bar_count + 1));
  int n = 0;
  for (int i = 0; times && i < seat->chart.bar_count; ++i) {
    const OtpvBar* b = &seat->chart.bars[i];
    if (branch_active(&seat->chart, b->branch, b->route)) times[n++] = b->time_ms;
  }
  practice_set_bars(&g->practice.at, times, n);
  free(times);
}

// PracticeTimingReview.Attempt
static void clear_review(OtpvGame* g) {
  free(g->practice.review);
  g->practice.review = NULL;
  g->practice.reviewed = 0;
}
static void keep_review(OtpvGame* g, int judged) {  // of the notes up to that one
  OtpvSeat* const seat = &g->seats[0];
  clear_review(g);
  g->practice.review = calloc((size_t)seat->chart.note_count + 1, sizeof *g->practice.review);
  if (!g->practice.review) return;
  g->practice.reviewed = seat->chart.note_count;
  for (int i = 0; i < seat->chart.note_count; ++i) {
    const OtpvNote* n = &seat->chart.notes[i];
    if (n->judged > judged) continue;
    g->practice.review[i].timed = n->timed;
    g->practice.review[i].offset_ms = n->offset_ms;
    g->practice.review[i].missed = n->missed && !n->skipped;
  }
}

static void open_pause(OtpvGame* g) {
  OtpvSeat* const seat = &g->seats[0];
  const OtpvLoadedChart* c = &seat->chart;
  PauseMenu* m = &g->pause;
  g->paused = 1;
  g->paused_ms = g->real_ms;
  m->practice = g->practice_mode;
  m->has_route = c->branch_count > 0;
  m->has_picture = g->has_picture;
  seat->press_count = seat->pad_faces = 0;  // InputManager.DropDelayed
  m->mode_offered = !g->dan_mode && !g->second;  // PlayMode.OffersModeSwitch
  m->back = g->dan_mode ? tr("返回") : NULL;
  for (int i = 0; i < c->branch_count; ++i)
    for (int k = 0; k < 3; ++k) m->mode_offered &= c->branches[i].routes[k] == k;  // HasAllRoutes
  m->song = song_played(g)->title;
  if (m->open && !m->closing) pause_menu_focus_first(m);
  else pause_menu_open(m);
}

// PracticeMode.Pause: at the first measure, or where the attempt was stopped. Unlike upstream, a start that was dragged to
// takes the first measure's place.
static void pause_practice(OtpvGame* g, int first) {
  emit(g, OTPV_ACT_PAUSE_SONG, NULL, 0, NULL, 0, 0, 0, 0);
  double position = g->song_ms;
  g->practice.rewinding = 0;
  practice_session(g, position);
  practice_bars(g);
  if (first) {
    position = practice_first(&g->practice.at);
    if (g->practice.has_entry) position = g->practice.at.bars[practice_measure_of(&g->practice.at, g->practice.entry_ms)];
    if (g->practice.has_start) position = g->practice.start;
    g->practice.has_entry = 0;
    practice_session(g, position);
  }
  practice_pause_at(&g->practice.at, position, g->real_ms);
  g->song_ms = position;
  clear_effects(g, &g->seats[0]);
  open_pause(g);
}

static OtpvPlayOptions play_options(const OtpvGame* g, const OtpvSeat* seat) {
  return (OtpvPlayOptions){seat->auto_play, seat->opt_speed, seat->opt_display, seat->opt_inverse,
                           seat->opt_random, seat->opt_neiro, g->practice.roll};
}
static void put_options(OtpvGame* g, OtpvSeat* seat, const OtpvPlayOptions* o) {
  seat->auto_play = o->auto_play;
  seat->opt_speed = o->speed;
  seat->opt_display = o->display;
  seat->opt_inverse = o->inverse;
  seat->opt_random = o->random;
  seat->opt_neiro = o->neiro;
  g->practice.roll = o->roll;
}

// PracticeMode's start: the menu's changes are this practice's alone.
static void enter_practice(OtpvGame* g) {
  clear_review(g);
  g->practice.own = play_options(g, &g->seats[0]);
  g->practice.rewinding = 0;
  g->practice.dragging = g->practice.has_start = g->practice.touched = 0;
  g->practice.furthest = 0.0;
  g->practice.at.speed = 10;
  g->practice.route = g->practice.has_entry ? g->practice.entry_route : OTPV_ROUTE_NORMAL;
}

// PracticeMode.UseChart
static void remake_practice_chart(OtpvGame* g) {
  OtpvSeat* const seat = &g->seats[0];
  clear_review(g);
  apply_modifiers(g, seat);
  reset_attempt(g, seat);
}
static void preview_practice(OtpvGame* g, double ms) {
  practice_session(g, ms);
  practice_bars(g);
  practice_pause_at(&g->practice.at, ms, g->real_ms);
}

// A step of a row's value, whether it changed anything.
static int step_pause_row(OtpvGame* g, PauseRow row, int step) {
  OtpvSeat* const seat = &g->seats[0];
  PracticeProgress* at = &g->practice.at;
  const double target = at->target;
  const int speed = at->speed;
  switch (row) {
    case PAUSE_MEASURE:
      practice_move(at, step, g->real_ms);
      place_branch_lane(seat, at->target);
      if (at->target != target) g->practice.has_start = 0;
      return at->target != target;
    case PAUSE_SPEED:
      practice_change_speed(at, step);
      return at->speed != speed;
    case PAUSE_ROUTE: {
      const int route = g->practice.route + step;
      if (route < OTPV_ROUTE_NORMAL || route > OTPV_ROUTE_MASTER) return 0;
      g->practice.route = route;
      preview_practice(g, target);
      return 1;
    }
    case PAUSE_OPT_AUTO: seat->auto_play = !seat->auto_play; return 1;
    case PAUSE_OPT_NEIRO: seat->opt_neiro = neiro_step(seat->opt_neiro, step); return 1;
    case PAUSE_PICTURE:
      g->picture_on = !g->picture_on;
      stage_show_picture(g->picture_on);
      return 1;
    case PAUSE_OPT_SPEED: seat->opt_speed = option_step_speed(seat->opt_speed, step); break;
    case PAUSE_OPT_DISPLAY: seat->opt_display = !seat->opt_display; break;
    case PAUSE_OPT_INVERSE: seat->opt_inverse = !seat->opt_inverse; break;
    case PAUSE_OPT_RANDOM:
      seat->opt_random = (seat->opt_random + step + 3) % 3;
      ++g->practice.roll;
      break;
    default: return 0;
  }
  remake_practice_chart(g);
  preview_practice(g, target);
  return 1;
}

static void note_pause_values(OtpvGame* g) {
  g->kept_picture = g->picture_on;
  if (!g->practice_mode) return;
  g->practice.kept = play_options(g, &g->seats[0]);
  g->practice.kept_target = g->practice.at.target;
  g->practice.kept_speed = g->practice.at.speed;
  g->practice.kept_route = g->practice.route;
  g->practice.kept_has_start = g->practice.has_start;
  g->practice.kept_start = g->practice.start;
}

// PracticeMode.PutBack
static void put_back_pause_values(OtpvGame* g) {
  OtpvSeat* const seat = &g->seats[0];
  g->picture_on = g->kept_picture;
  stage_show_picture(g->picture_on);
  if (!g->practice_mode) return;
  const int remade = seat->opt_speed != g->practice.kept.speed || seat->opt_display != g->practice.kept.display ||
                     seat->opt_inverse != g->practice.kept.inverse || seat->opt_random != g->practice.kept.random;
  put_options(g, seat, &g->practice.kept);
  g->practice.at.speed = g->practice.kept_speed;
  g->practice.route = g->practice.kept_route;
  g->practice.has_start = g->practice.kept_has_start;
  g->practice.start = g->practice.kept_start;
  if (remade) remake_practice_chart(g);
  preview_practice(g, g->practice.kept_target);
}

static void pause_act(OtpvGame* g, PauseEvent e) {
  switch (e.act) {
    case PAUSE_NOTHING: return;
    case PAUSE_STEP:
      if (step_pause_row(g, e.row, e.step)) sfx(g, OTPV_ACT_SFX_MOVE);
      return;
    case PAUSE_MOVED: sfx(g, OTPV_ACT_SFX_MOVE); return;
    case PAUSE_REVERT:
      sfx(g, OTPV_ACT_SFX_MOVE);
      put_back_pause_values(g);
      return;
    case PAUSE_ADJUST: note_pause_values(g); break;
    case PAUSE_KEEP: break;
    case PAUSE_CHOSEN:
      if (g->practice_mode && e.row == PAUSE_RESTART) {  // the menu stays
        clear_review(g);
        g->practice.furthest = 0.0;
        reset_attempt(g, &g->seats[0]);
        pause_practice(g, 1);
        break;
      }
      g->pause_choice = e.row;
      pause_menu_close(&g->pause, g->practice_mode && e.row == PAUSE_RESUME ? PAUSE_OPEN_SEC : PAUSE_FADE_SEC);
      break;
  }
  sfx(g, OTPV_ACT_SFX_OK);
}

// PracticeProgress.PlaybackStart, on the chart's clock.
static double playback_start(const OtpvGame* g) {
  const double judge = g->seats[0].auto_play ? 0.0 : g->seats[0].played.judge_offset_ms;
  return g->practice.at.target + (fmin(0.0, judge) - PRACTICE_LEAD_MS) * g->song_rate;
}

// A finger puts a note on the judge's circle to some ms, and as often behind it as before it: what a press at the very start
// would still find 良 is played as well.
static void take_held_notes(OtpvGame* g) {
  OtpvSeat* const seat = &g->seats[0];
  double good, ok, bad;
  play_windows(g, seat, &good, &ok, &bad);
  for (int i = 0; i < seat->chart.note_count; ++i) {
    OtpvNote* const n = &seat->chart.notes[i];
    if (n->skipped && !note_is_long(n) && n->time_ms >= g->practice.start_ms - good) n->skipped = n->state = n->missed = 0;
  }
}

// PracticeMode.BeginAttempt: the lane scrolls back to the lead-in. The music is put there meanwhile, as
// reading the file takes the console a while.
static void begin_attempt(OtpvGame* g) {
  clear_review(g);
  reset_attempt(g, &g->seats[0]);
  practice_session(g, g->practice.at.target);
  if (g->practice.has_start && g->practice.at.target == g->practice.start) take_held_notes(g);
  g->practice.rewinding = 1;
  practice_rewind(&g->practice.at, playback_start(g), g->real_ms);
  emit(g, OTPV_ACT_SEEK_SONG, NULL, playback_start(g) + game_audio_offset_ms(g) * g->song_rate, NULL, 0,
       g->practice.at.speed, 0, 0);
}

// PlayScene.Restart
static void restart_play(OtpvGame* g) {
  if (g->dan_mode) {
    emit(g, OTPV_ACT_STOP_SONG, NULL, 0, NULL, 0, 0, 0, 0);
    dan_begin(g, 1);
  } else {
    g->keeps_picture = 1;
    switch_scene(g, OTPV_SCREEN_PLAY);
  }
}

// What closed the menu happens once it is gone.
static void leave_pause(OtpvGame* g) {
  OtpvSeat* const seat = &g->seats[0];
  if (g->pause_choice == PAUSE_RESUME && g->practice_mode) {
    begin_attempt(g);
  } else if (g->pause_choice == PAUSE_RESUME) {
    g->paused = 0;
    // Meanwhile the lane was not shown: what it samples on the frame's clock comes back that much later.
    g->paused_ms = g->real_ms - g->paused_ms;
    const float away = (float)(g->paused_ms * 0.001);
    for (int i = 0; i < seat_count(g); ++i) {
      OtpvSeat* const shown = &g->seats[i];
      run_down(&shown->flash_l_don, away);
      run_down(&shown->flash_r_don, away);
      run_down(&shown->flash_l_ka, away);
      run_down(&shown->flash_r_ka, away);
      run_down(&shown->judge_timer, away);
      run_down(&shown->combo_pop, away);
    }
    emit(g, OTPV_ACT_RESUME_SONG, NULL, 0, NULL, 0, 0, 0, 0);
  } else if (g->pause_choice == PAUSE_BACK) {
    emit(g, OTPV_ACT_STOP_SONG, NULL, 0, NULL, 0, 0, 0, 0);
    switch_scene(g, g->dan_mode ? OTPV_SCREEN_DAN_SELECT : way_back(g));
  } else if (g->pause_choice == PAUSE_MODE) {
    // SceneSwitcher.SwitchPlayMode: the song is loaded anew, behind its curtain. Practice begins in the
    // measure that was being played.
    g->practice.has_entry = !g->practice_mode;
    g->practice.entry_ms = g->song_ms;
    g->practice.entry_route = branch_display_at(&seat->chart, g->song_ms);
    emit(g, OTPV_ACT_STOP_SONG, NULL, 0, NULL, 0, 0, 0, 0);
    while (load_curtain(g, 1)) {}
    g->loading_over_play = 1;
    open_loading(g, 0);
  } else {
    restart_play(g);
  }
}

// SongOptions' values, on the panel of song select and on the pause menu's of practice.
static const char* option_on(int on) { return on ? TRC("options", "开") : TRC("options", "关"); }
static const char* option_random(int random) { return random == 2 ? tr("乱来") : random == 1 ? tr("随性") : option_on(0); }

static void show_pause_values(OtpvGame* g) {
  OtpvSeat* const seat = &g->seats[0];
  PauseMenu* m = &g->pause;
  snprintf(m->value[PAUSE_PICTURE], sizeof m->value[0], "%s", option_on(g->picture_on));
  if (!g->practice_mode) return;
  const PracticeProgress* at = &g->practice.at;
  char time[24];
  m->route = g->practice.route;
  snprintf(m->value[PAUSE_MEASURE], sizeof m->value[0], "%d / %d", at->measure + 1, at->count);
  snprintf(m->value[PAUSE_SPEED], sizeof m->value[0], "%d.%d×", at->speed / 10, at->speed % 10);
  if (!at->count || fabs(at->target - at->bars[at->measure]) < 0.5) {
    snprintf(m->detail, sizeof m->detail, tr("从第 %d 小节 · %d.%d× · 2 秒准备"), at->measure + 1, at->speed / 10, at->speed % 10);
  } else {
    scrub_time(time, sizeof time, at->target);
    snprintf(m->detail, sizeof m->detail, tr("从 %s · %d.%d× · 2 秒准备"), time, at->speed / 10, at->speed % 10);
  }
  scrub_time(time, sizeof time, at->position);
  snprintf(m->place, sizeof m->place, tr("起点 %s · 第 %d / %d 小节"), time, at->measure + 1, at->count);
  snprintf(m->value[PAUSE_OPT_AUTO], sizeof m->value[0], "%s", option_on(g->seats[0].auto_play));
  snprintf(m->value[PAUSE_OPT_SPEED], sizeof m->value[0], "%d.%d", seat->opt_speed / 10, seat->opt_speed % 10);
  snprintf(m->value[PAUSE_OPT_DISPLAY], sizeof m->value[0], "%s", option_on(seat->opt_display));
  snprintf(m->value[PAUSE_OPT_INVERSE], sizeof m->value[0], "%s", option_on(seat->opt_inverse));
  snprintf(m->value[PAUSE_OPT_RANDOM], sizeof m->value[0], "%s", option_random(seat->opt_random));
  snprintf(m->value[PAUSE_OPT_NEIRO], sizeof m->value[0], "%s", settings_neiro_name(seat->opt_neiro));
}

static void update_pause(OtpvGame* g, float dt_sec, uint32_t pressed) {
  OtpvSeat* const seat = &g->seats[0];
  if (g->practice_mode) {
    if (!g->pointer.down) g->practice.dragging = 0;
    if (g->practice.dragging) {  // the buttons wait for the finger, but that it starts where the finger is by now
      if (pressed & (OTPV_BTN_START | OTPV_BTN_CROSS)) g->practice.dragging = 0;
      else pressed = 0;
    }
    // The lane, GOGO and the stage are shown where the cursor is, or on its way there.
    double start_ms;
    practice_update(&g->practice.at, g->real_ms);
    g->song_ms = g->practice.at.position;
    seat->gogo_active = branch_gogo_at(&seat->chart, g->song_ms, &start_ms);
    seat->gogo_timer = (float)((g->song_ms - start_ms) * 0.001);
    seat->cur_bpm = branch_bpm_at(&seat->chart, g->song_ms);
  }
  drive_play_dons(g);  // DonView.LateUpdate
  if (g->cover) return;  // closed already, and on its way to another scene
  if (g->practice.rewinding && g->practice_mode) {
    if (g->practice.at.scrolling) return;
    g->practice.rewinding = 0;
    g->paused = 0;
    g->last_beat_idx = -100;
    place_branch_lane(seat, g->song_ms);
    emit(g, OTPV_ACT_RESUME_SONG, NULL, 0, NULL, 0, 0, 0, 0);
    return;
  }
  if (g->pause.closing && g->pause_choice == PAUSE_MODE) load_curtain(g, 0);
  if (pause_menu_update(&g->pause, dt_sec)) {
    leave_pause(g);
    return;
  }
  const PauseEvent held = pause_menu_repeat(&g->pause, dt_sec);
  pause_act(g, held.act != PAUSE_NOTHING ? held : pause_menu_input(&g->pause, pressed));
  show_pause_values(g);
}

// PlayScene.TogglePause during play
static void pause_play(OtpvGame* g) {
  if (g->practice_mode) {
    keep_review(g, g->seats[0].judged);
    pause_practice(g, 0);
  } else {
    open_pause(g);
    emit(g, OTPV_ACT_PAUSE_SONG, NULL, 0, NULL, 0, 0, 0, 0);
  }
  show_pause_values(g);
}

// Faces are bits of KEY_LEFT_DON to KEY_RIGHT_KA; where it is known which was struck first, that one stands above them.
#define STRUCK_FIRST(face) (((face) + 1) << 4)

// InputManager.DrumDelay: the faces struck now, or as long ago as the settings have them wait. `age_ms`: how long
// before the frame's time that was (InputPress.Time): a finger's, as buttons do not say.
static int drum_presses(OtpvGame* g, OtpvSeat* seat, uint32_t pressed, double* age_ms) {
  int faces = seat->pad_faces;  // with the finger that came first, STRUCK_FIRST
  seat->pad_faces = 0;
  *age_ms = faces ? seat->pad_age_ms : 0.0;
  for (int i = KEY_LEFT_DON; i <= KEY_RIGHT_KA; ++i)
    if (pressed & (uint32_t)g->settings.keys[i]) faces |= 1 << i;
  if (!seat->played.input_delay_ms) return faces;
  const double now = g->real_ms + g->late_ms;  // the clock's
  if (faces && seat->press_count < (int)(sizeof seat->presses / sizeof seat->presses[0])) {
    seat->presses[seat->press_count].due_ms = now - *age_ms + seat->played.input_delay_ms;
    seat->presses[seat->press_count++].faces = faces;
  }
  if (!seat->press_count || seat->presses[0].due_ms > now) return 0;
  faces = seat->presses[0].faces;
  *age_ms = now - seat->presses[0].due_ms;
  memmove(seat->presses, seat->presses + 1, sizeof seat->presses[0] * (size_t)--seat->press_count);
  return faces;
}

// PlayerLane.Advance: a press is judged where the chart was when it happened, before the frame's own time passes the
// notes it could still hit; no earlier than the frame before, and at the frame's where that is not its last step
// (PressTimeMap).
static void advance_seat(OtpvGame* g, OtpvSeat* seat, uint32_t pressed) {
  if (seat->recorded) {  // its presses come by strike_at, ahead of this
    advance_to(g, seat, g->song_ms, 0);
    return;
  }
  double age_ms;
  const int faces = drum_presses(g, seat, pressed, &age_ms);
  const double step_ms = (play_now_ms(g, seat) - seat->advanced_ms) / g->song_rate;
  seat->press_age_ms = step_ms > 0.0 && step_ms <= 500.0 ? fmax(0.0, fmin(age_ms, step_ms)) : 0.0;
  play_advance(g, seat);

  // PlayerLane.HitFirstDrumPress: a frame judges one press, later ones in it are dropped.
  if (faces && !seat->auto_play && !(g->dan_mode && !dan_accepts_hits(g))) {
    // The exception is the other colour when the first left a Kadon waiting for it. Buttons of one frame
    // come in no order: ka before don, left before right.
    const int left[2] = {1 << KEY_LEFT_DON, 1 << KEY_LEFT_KA}, right[2] = {1 << KEY_RIGHT_DON, 1 << KEY_RIGHT_KA};
    const int first = (faces >> 4) - 1;
    const int ka = first >= 0 ? first >= KEY_LEFT_KA : (faces & (left[1] | right[1])) != 0;
    handle_drum_hit(g, seat, ka, first >= 0 ? first == KEY_RIGHT_DON || first == KEY_RIGHT_KA : !(faces & left[ka]));
    if ((faces & (left[!ka] | right[!ka])) && kadon_waits(g, seat, seat->kadon_waiting) && seat->kadon_first_ka == ka)
      handle_drum_hit(g, seat, !ka, !(faces & left[!ka]));
  }
  seat->pad_sounded = 0;
  if (seat->press_age_ms > 0.0) {
    seat->press_age_ms = 0.0;
    play_advance(g, seat);
  }
  seat->advanced_ms = play_now_ms(g, seat);
}

// The port's own: AUTO strikes by itself, so there is no touch drum while it is on.
static int drum_pad_shown(const OtpvGame* g) { return g->settings.drum_pad && !g->seats[0].auto_play; }

// DrumPad.enabled: not once the play is paused, over or being left (PlayScene.DisableDrumPads).
static int drum_pad_enabled(const OtpvGame* g) {
  return g->screen == OTPV_SCREEN_PLAY && drum_pad_shown(g) && !g->paused && !g->ending_active && g->cover != 1;
}

static int on_pause_button(int x, int y) { return (x - 60) * (x - 60) + (y - 36) * (y - 36) < 36 * 36; }
// In a round the plate that leaves is there instead.
static int on_button(int leaves, int x, int y) {
#ifdef OTPV_ROOMS
  if (leaves) return room_play_on_leave(x, y);
#endif
  (void)leaves;
  return on_pause_button(x, y);
}
// Over the size's bits: that plate is there; there is neither.
#define DRUM_IN_ROUND 1024
#define DRUM_ALONE 2048

static int has_pause(const OtpvGame* g) { return !in_round(g) && (!g->second || !g->second->stays); }

int game_drum_now(const OtpvGame* g) {
  if (!drum_pad_enabled(g) || !g->song_running || g->seats[0].opt_neiro < 0 || g->seats[0].played.input_delay_ms || (g->dan_mode && !dan_accepts_hits(g))) return 0;
  return 1 | (g->settings.drum_pad_sides ? 2 : 0) | g->settings.drum_pad_size << 2 | (has_leave(g) ? DRUM_IN_ROUND : has_pause(g) ? 0 : DRUM_ALONE);
}

int game_drum_sound(int drum, int x, int y) {
  if (!drum || (!(drum & DRUM_ALONE) && on_button(drum & DRUM_IN_ROUND, x, y))) return 0;
  const int face = settings_drum_pad_zone((drum & 2) != 0, (drum & (DRUM_IN_ROUND - 1)) >> 2, x, y);
  return face == KEY_LEFT_KA || face == KEY_RIGHT_KA ? 2 : 1;
}

static void note_lane_touch(OtpvGame* g, int x, int y);
// DrumPad.TryHit: wherever a finger comes down on the play screen, but on its button.
int game_touch_drum(OtpvGame* g, int x, int y) {
  OtpvSeat* const seat = &g->seats[0];
  if (!drum_pad_enabled(g)) return 0;
  if ((has_leave(g) || has_pause(g)) && on_button(has_leave(g), x, y)) return 0;
  note_lane_touch(g, x, y);
  const int face = settings_drum_pad_zone(g->settings.drum_pad_sides, g->settings.drum_pad_size, x, y);
  g->pad_at_ms[g->settings.drum_pad_sides && (face == KEY_RIGHT_DON || face == KEY_RIGHT_KA)] = g->real_ms;
  if (!g->song_running) return 1;  // behind the curtain, and between a course's songs, it only squeezes
  if (!seat->pad_faces) {
    seat->pad_faces = STRUCK_FIRST(face);
    seat->pad_age_ms = g->touch_age_ms;
  }
  seat->pad_faces |= 1 << face;
  return 1;
}

// ---- practice's lane, dragged by a finger (scrub.h); the port's own
static int on_lane(int x, int y);
static LaneHold held_on_lane(const OtpvGame* g, int x, int y);

static int lane_drags(const OtpvGame* g) {
  return g->screen == OTPV_SCREEN_PLAY && g->practice_mode && !g->dan_mode && !g->second && !in_round(g) && g->song_running && !g->cover &&
         !g->intro_curtain && !g->ending_active && (!g->paused || (g->pause.open && !g->pause.closing && !g->practice.rewinding));
}

static void note_lane_touch(OtpvGame* g, int x, int y) {
  g->practice.touched = lane_drags(g) && !g->paused && on_lane(x, y);
  if (!g->practice.touched) return;
  g->practice.touched_ms = g->real_ms;
  g->practice.before = g->seats[0];
}

static void drag_lane(OtpvGame* g, int x) {
  const double ms = scrub_at(&g->practice.map, x);
  practice_pause_at(&g->practice.at, ms, g->real_ms);
  g->practice.start = g->song_ms = ms;
  g->practice.has_start = 1;
  place_branch_lane(&g->seats[0], ms);
}

// The music and the attempt stop, as by the pause key; and the attempt does so where the finger came down, whose stroke
// was judged at once, as nobody knew then that it would go on. What lies at (x, y) is held, by the finger at `from_x`.
static void begin_lane_drag(OtpvGame* g, int x, int y, int from_x) {
  OtpvSeat* const seat = &g->seats[0];
  const PracticeProgress* const at = &g->practice.at;
  if (!g->paused) {
    keep_review(g, g->practice.before.judged);
    *seat = g->practice.before;
    pause_practice(g, 0);
  }
  g->practice.touched = 0;
  g->pause.adjusting = g->pause.held = 0;
  const double ms = at->position, speed = seat->opt_speed > 0 ? seat->opt_speed / 10.0 : 1.0;
  const double last = at->count ? at->bars[at->count - 1] : 0.0;
  const LaneHold hold = held_on_lane(g, x, y);
  g->song_ms = ms;
  scrub_begin(&g->practice.map, &seat->chart, &hold, speed, fmin(ms, practice_first(at)), fmax(ms, fmax(last, seat->chart.duration_ms)), ms, from_x);
  g->practice.dragging = 1;
  drag_lane(g, from_x);
  show_pause_values(g);
}

int game_lane_slid(OtpvGame* g, int from_x, int from_y, int x, int y) {
  if (!g->practice.touched || g->paused || !lane_drags(g) || !on_lane(from_x, from_y) ||
      !scrub_drags(1, x - from_x, y - from_y, g->real_ms - g->practice.touched_ms)) return 0;
  begin_lane_drag(g, x, y, x);  // the notes went on since it came down
  return 1;
}

// A pointer's move, whether it is the lane's: where the drum takes no finger, and over the paused lane.
static int pointer_on_lane(OtpvGame* g, int x, int y) {
  if (g->practice.dragging) {
    drag_lane(g, x);
    return 1;
  }
  if (!g->pointer.lane || !lane_drags(g)) return 0;
  if (g->paused ? g->pointer.dragging : !g->practice.touched) return 0;  // the list's already; from before the attempt
  if (!scrub_drags(!g->paused, x - g->pointer.start_x, y - g->pointer.start_y, g->real_ms - g->practice.touched_ms)) return 0;
  if (!g->paused) begin_lane_drag(g, x, y, x);
  else begin_lane_drag(g, g->pointer.start_x, g->pointer.start_y, g->pointer.start_x + (x < g->pointer.start_x ? -SCRUB_PAUSED_PX : SCRUB_PAUSED_PX));
  drag_lane(g, x);
  g->pointer.spent = 1;
  g->pointer.lane = 0;
  return 1;
}

// EndingView.Begin: how long it runs, in seconds. The scene waits for the longest of them.
static float begin_ending(OtpvGame* g, OtpvSeat* seat) {
  take_result(g, seat);
  seat->ending_crown = seat->res_crown;
  don_of(g, seat);
  don3d_ending(seat->res_clear, seat->bad);
  don_done();
  const float lasts = seat->ending_crown >= 2 ? 5.4166665f : 3.0f;
  if (!heard(g, seat)) return lasts;
  if (seat->ending_crown == 0) emit(g, OTPV_ACT_SFX_ENDING_FAIL, NULL, 0, NULL, 0, 0, 0, 0);
  else if (seat->ending_crown == 1) emit(g, OTPV_ACT_SFX_ENDING_CLEAR, NULL, 0, NULL, 0, 0, 0, 0);
  else if (seat->ending_crown == 2) emit(g, OTPV_ACT_SFX_ENDING_FULLCOMBO, NULL, 0, NULL, 0, 0, 0, 0);
  else emit(g, OTPV_ACT_SFX_ENDING_DONDERFUL, NULL, 0, NULL, 0, 0, 0, 0);
  return lasts;
}

// KEY_PAUSE, and START where nothing else is on it.
static uint32_t pause_keys(const OtpvGame* g) {
  int bound = 0;
  for (int i = 0; i < KEYS; ++i) bound |= g->settings.keys[i];
  return (uint32_t)(g->settings.keys[KEY_PAUSE] | (OTPV_BTN_START & ~bound));
}

#ifdef OTPV_ROOMS
static int over_room(const OtpvGame* g) { return g->remote.on || (in_round(g) && g->round.over_room); }
static void round_failed(OtpvGame* g, const char* code) {
  if (in_round(g)) room_play_failed(&g->round, code);
  else if (g->second && g->second->failed) g->second->failed(g->second->of, g, code);
}
static int asks_to_leave(OtpvGame* g, uint32_t pressed) {
  const int asked = g->round_leave || (pressed & pause_keys(g));
  g->round_leave = 0;
  return asked;
}
#else
static int over_room(const OtpvGame* g) { (void)g; return 0; }
static void round_failed(OtpvGame* g, const char* code) { (void)g; (void)code; }
static int asks_to_leave(OtpvGame* g, uint32_t pressed) { return (void)g, (void)pressed, 0; }
#endif

static void update_screen(OtpvGame* g, float dt_sec, double external_song_ms, int use_external_clock,
                          uint32_t pressed) {
  OtpvSeat* const seat = &g->seats[0];
  if (dt_sec > 0.05f) dt_sec = 0.05f;
  g->time_sec += dt_sec;
  g->frame_sec = dt_sec;

  if (g->screen == OTPV_SCREEN_PLAY) {
    g->real_ms += dt_sec * 1000.0;
    for (int i = 0; i < seat_count(g); ++i) {
      if (g->seats[i].score_pop_timer > 0.0f) g->seats[i].score_pop_timer -= dt_sec;
      show_stage_state(g, &g->seats[i], dt_sec);
    }
  }
#ifdef OTPV_ROOMS
  if (in_round(g) && g->screen != OTPV_SCREEN_ROOM && g->screen != OTPV_SCREEN_SELECT) run_round(g, dt_sec);
#endif
  if (g->second && g->second->frame) g->second->frame(g->second->of, g, dt_sec);
#ifdef OTPV_ROOMS
  remote_scene_follow(g, dt_sec);  // after what the play does first in a frame
#endif
  // The sticks are buttons of their own where they strike the drum, and where the settings wait for one to bind.
  const int raw = (g->screen == OTPV_SCREEN_PLAY && !g->paused) ||
                  (g->screen == OTPV_SCREEN_ENTRY && g->overlay.open && g->overlay.zone == ZONE_CAPTURE);
  g->menu_held = g->held;
  menu_buttons(&g->spent, !raw && !g->cover, &pressed, &g->menu_held);
  if (game_unseen(g) && !scene_whole(g, dt_sec)) {
#ifdef OTPV_ROOMS
    remote_scene_hidden(g, dt_sec);
#endif
    return;
  }
  if (g->screen == OTPV_SCREEN_PLAY && g->intro_curtain) {
    g->intro_curtain_t += dt_sec;
    if (g->intro_curtain_t >= CURTAIN_SEC) {
      g->intro_curtain = 0;
      curtain_free();
    }
  }
  if (g->screen == OTPV_SCREEN_PLAY && g->dan_mode) dan_run_covered(g, dt_sec);

  // What the scene will show later on may still be coming when it has opened.
  if (g->settling && !game_unseen(g) && !skin_settle() && !g->cover && !g->intro_curtain) {
    g->settling = 0;
    skin_expect(NULL);
  }

  if (seat->opt_nudge_timer > 0.0f) seat->opt_nudge_timer = fmaxf(0.0f, seat->opt_nudge_timer - dt_sec);

  if (g->cover) {
    g->cover_t += dt_sec;
    pressed = 0;
    if (g->cover == 1 && g->cover_t >= COVER_CLOSE_SEC) {
      hide_scene(g);
      arrive(g);
      preload_scene(g);
      g->cover = 2;
      g->cover_t = -COVER_WAIT_SEC;  // still shut, the new scene already running
      return;
    }
    if (g->cover == 2 && g->cover_t >= COVER_OPEN_SEC) {
      g->cover = 0;
    }
  }

  if (g->screen == OTPV_SCREEN_TITLE) {
    title_update(g, dt_sec);
    return;
  }
#ifdef OTPV_ROOMS
  if (g->screen == OTPV_SCREEN_ROOM) {
    update_room(g, dt_sec, pressed);
    return;
  }
  if (g->screen == OTPV_SCREEN_REMOTE) {
    const int panel = g->login.open;
    remote_scene_update(g, dt_sec, pressed);
    if (g->screen == OTPV_SCREEN_REMOTE) run_login(g, dt_sec, pressed, panel);
    return;
  }
#endif

  // ---------------------------------------------------------------- Entry
  if (g->screen == OTPV_SCREEN_ENTRY) {
    update_entry(g, dt_sec, pressed);
    return;
  }

  // ---------------------------------------------------------------- Song Select
  if (g->screen == OTPV_SCREEN_SELECT) {
#ifdef OTPV_ROOMS
    if (in_room(g)) {
      update_select(g, dt_sec, pressed);
      return;
    }
#endif
    if (g->song_count > 0) update_select(g, dt_sec, pressed);
    return;
  }

  // ---------------------------------------------------------------- Song Loading Curtain
  if (g->screen == OTPV_SCREEN_LOADING) {
    if (g->loading_over_ghost) ghost_select_update(g, dt_sec, 0);
    if (g->loading_over_ghost == 2) {  // song select has the curtain ready before it leaves
      if (load_curtain(g, 0)) return;
      g->loading_over_ghost = 1;
    }
    g->loading_timer += dt_sec;
    if (g->loading_over_ghost && g->loading_timer >= CURTAIN_SEC) {
      g->loading_over_ghost = 0;
      ghost_select_leave(g);
    }
    // The curtain closes over song select, SongLoadingScene keeps it shut for minimumSeconds = 2, the
    // play scene gets 50 ms more, then it opens over that.
    if (g->loading_timer < CURTAIN_SEC && g->loading_over_play) {
      g->real_ms += dt_sec * 1000.0;
      drive_play_don(g, seat);
    } else if (g->loading_timer < CURTAIN_SEC && !over_room(g) && !g->loading_over_ghost) {
      g->sel_ms += dt_sec * 1000.0;
      animate_select(g, dt_sec);
    }
    if (g->cover) return;
    if (g->loading_over_play && g->loading_timer >= CURTAIN_SEC) {
      g->loading_over_play = 0;
      if (g->practice_mode) put_options(g, seat, &g->practice.own);
      g->practice_mode = !g->practice_mode;
    }
    const int shut = g->loading_timer >= CURTAIN_SEC;
    if (shut && g->loading_step == PRELOAD_BEGIN && !g->loading_files) read_song_ahead(g);
    int loading = shut && g->loading_error < 0 && preload_play(g);
    if (shut && !g->loading_files) wait_for_stage(g, dt_sec, pressed);
    if (g->loading_error >= 0) {  // SongLoadingScene.errorSeconds, then back to the songs
      stage_choose_give_up();
      g->loading_error += dt_sec;
      if (g->loading_error >= 3.0f && g->loading_timer >= CURTAIN_SEC) switch_scene(g, way_back(g));
      return;
    }
    if (g->loading_files) {
      if (pressed & OTPV_BTN_CROSS) online_cancel_prepare();
      OnlinePrepare files;
      online_prepare_state(&files);
      curtain_status(files.status, files.state < 0);
      if (files.state < 0) {
        g->loading_error = 0;
        round_failed(g, "DOWNLOAD_FAILED");
      }
      if (files.state <= 0) return;
      OtpvSongEntry* song = song_played(g);
      snprintf(song->tja_path, sizeof song->tja_path, "%s", files.tja_path);
      snprintf(song->ogg_path, sizeof song->ogg_path, "%s", files.ogg_path);
      song->offset_sec = files.offset_sec;
      snprintf(g->online_lyrics, sizeof g->online_lyrics, "%s", files.lyrics_path);
      snprintf(g->online_background, sizeof g->online_background, "%s", files.background_path);
      g->loading_files = 0;
      curtain_status("", 0);
      if (shut) read_song_ahead(g);
    }
    if (shut && g->second && g->second->loads && song_ahead_ready()) loading |= g->second->loads(g->second->of, g, pressed);
    if (shut && !loading) {
      loading = !song_ahead_ready();
      if (!loading && song_ahead_chart(0) && !g->loading_chart) {
        g->loading_chart = loading = 1;
        for (int i = 0; i < seat_count(g); ++i) {
          chart_pictures(g, song_ahead_chart(i), skin_expect_too);
          expect_badges(&g->seats[i]);
        }
        g->loading_step = PRELOAD_SETTLE;
      }
      // Who comes with a look of their own comes in it, unless that takes too long.
      loading |= g->second && g->loading_timer < DRESS_WAIT_SEC && !don3d_dressed();
    }
    if (!loading && g->loading_timer >= CURTAIN_SEC + 2.0f) {
      if (wait_for_measure(g, song_played(g)->ogg_path, pressed)) {
        curtain_status(tr("正在加载音频…"), 0);
        return;
      }
      if (g->measure_wait) curtain_status("", 0);
      hide_scene(g);
      g->music_missing = 0;
      start_song(g);
      if (g->screen == OTPV_SCREEN_PLAY && g->music_missing && g->second && g->second->failed) {  // SongLoadingScene.DecodeAudio
        g->screen = OTPV_SCREEN_LOADING;
        emit(g, OTPV_ACT_STOP_SONG, NULL, 0, NULL, 0, 0, 0, 0);
        g->loading_error = 0;
        round_failed(g, "AUDIO_LOAD_FAILED");
        curtain_status(tr("无法加载音频"), 1);
      } else if (g->screen == OTPV_SCREEN_PLAY) {
        g->intro_curtain = 1;
        g->intro_curtain_t = -COVER_WAIT_SEC;  // still shut, while the play screen is drawn for the first time
      } else {
        g->loading_error = 0;
        round_failed(g, "CHART_LOAD_FAILED");
        curtain_status(tr("无法加载谱面"), 1);
      }
    }
    return;
  }

  if (g->screen == OTPV_SCREEN_RESULT) {
    update_result(g, dt_sec, pressed);
    return;
  }
  if (g->screen == OTPV_SCREEN_DAN_SELECT) {
    dan_update_select(g, dt_sec, pressed);
    return;
  }
  if (g->screen == OTPV_SCREEN_DAN_LOADING) {
    dan_update_loading(g, dt_sec, pressed);
    return;
  }
  if (g->screen == OTPV_SCREEN_DAN_RESULT) {
    dan_update_result(g, dt_sec, pressed);
    return;
  }
  if (g->screen == OTPV_SCREEN_GHOST_SELECT) {
    ghost_select_update(g, dt_sec, pressed);
    return;
  }

  // ---------------------------------------------------------------- Play
  if (!g->song_running) {
    drive_play_dons(g);
    if (g->cover || g->intro_curtain || (g->dan_mode && dan_covered(g))) return;
#ifdef OTPV_ROOMS
    if (in_round(g) && !round_begins(g, asks_to_leave(g, pressed))) return;
#endif
    if (g->second && g->second->starts) {
      g->song_running = g->second->starts(g->second->of, g, asks_to_leave(g, pressed));
      return;
    }
    g->song_running = 1;
    if (g->practice_mode) {
      pause_practice(g, 1);
      show_pause_values(g);
      return;
    }
    emit(g, OTPV_ACT_RESUME_SONG, NULL, 0, NULL, 0, 0, 0, 0);
    return;
  }
  if (g->ending_active) {
    // PlayScene.UpdateEnding: the play's visuals go on under the ending
    g->ending_t += dt_sec;
    g->song_ms += dt_sec * 1000.0;
    for (int i = 0; i < seat_count(g); ++i) run_lane_effects(&g->seats[i], dt_sec, dt_sec);
    if (g->second) g->second->play(g->second->of, g, &g->seats[1]);
    for (int i = 0; i < seat_count(g); ++i) show_play_visuals(g, &g->seats[i]);
    if (g->ending_t < g->ending_duration || g->cover) return;
    if (g->second && g->second->over) g->second->over(g->second->of, g);
    else switch_scene(g, g->dan_mode ? OTPV_SCREEN_DAN_RESULT : OTPV_SCREEN_RESULT);
    return;
  }
  if (g->paused) {
    update_pause(g, dt_sec, pressed);
    return;
  }
#ifdef OTPV_ROOMS
  if (in_round(g)) {
    if (g->round.off) return;
    if (!g->cover && asks_to_leave(g, pressed) && room_play_leave(&g->round, &g->room)) {
      leave_round(g);
      return;
    }
  }
#endif
  if (g->second && g->second->goes_on && !g->second->goes_on(g->second->of, g, !g->cover && asks_to_leave(g, pressed))) return;
  const int* const keys = g->settings.keys;
  if (has_pause(g) && (pressed & pause_keys(g))) {
    pause_play(g);
    return;
  }
  if ((pressed & (uint32_t)keys[KEY_RESTART]) && has_pause(g) && !g->practice_mode && !g->cover) {  // mode.RestartKey
    restart_play(g);
    return;
  }

  // Advance song clock
  double previous_ms = g->song_ms;
  if (use_external_clock) g->song_ms = external_song_ms - game_audio_offset_ms(g) * g->song_rate;
  else g->song_ms += (double)dt_sec * 1000.0 * g->song_rate;
  for (int i = 0; i < seat_count(g); ++i) {
    OtpvSeat* const played = &g->seats[i];
    run_lane_effects(played, (float)fmax(0, (g->song_ms-previous_ms)/1000.0), dt_sec);
    played->gogo_active = branch_gogo_at(&played->chart, g->song_ms, NULL);
    played->cur_bpm = branch_bpm_at(&played->chart, g->song_ms);
  }

  // Subtle metronome click when no BGM OGG is loaded
  if (seat->cur_bpm > 20.0) {
    const double beat_ms = 60000.0 / seat->cur_bpm;
    const int beat_idx = (int)floor(g->song_ms / beat_ms);
    if (beat_idx != g->last_beat_idx && g->song_ms <= seat->chart.duration_ms + 500.0) {
      g->last_beat_idx = beat_idx;
      if (beat_idx >= 0) {
        emit(g, (beat_idx % 4 == 0) ? OTPV_ACT_SFX_TICK_BAR : OTPV_ACT_SFX_TICK,
             NULL, 0, NULL, 0, 0, 0, 0);
      }
    }
  }

  advance_seat(g, seat, pressed);
  if (g->second) g->second->play(g->second->of, g, &g->seats[1]);
  for (int i = 0; i < seat_count(g); ++i) show_play_visuals(g, &g->seats[i]);
  if (g->dan_mode) {
    dan_run(g, dt_sec);
    return;
  }

  // SongEnd (SongEnd.Of): last note/roll end + 2 s, then EndingView's clip precedes Result.
  if (g->practice_mode)
    g->practice.furthest = fmax(g->practice.furthest, practice_fraction(&g->practice.at, g->song_ms, seat->chart.duration_ms));
  if (g->song_ms > ending_at_ms(g, seat) && (!g->second || g->song_ms > ending_at_ms(g, &g->seats[1]))) {
    if (g->practice_mode) {  // PracticeMode.Finish
      keep_review(g, seat->judged);
      pause_practice(g, 1);
      show_pause_values(g);
      return;
    }
#ifdef OTPV_ROOMS
    if (in_round(g)) {
      const MultiPlay now = play_told(g, seat);
      room_play_update(&g->round, &g->room, &now, seat->gauge >= clear_cells(g, seat) * 200, 1, 0);
      room_play_finish(&g->round);
    }
#endif
    g->ending_duration = begin_ending(g, seat);
    if (g->second && g->second->finished) g->second->finished(g->second->of, g);
    if (g->second) {  // EndingView: until the longest of them is through
      OtpvSeat* const other = &g->seats[1];
      other->no_ending = g->second->ends && !g->second->ends(g->second->of, g, other);
      if (!other->no_ending) g->ending_duration = fmaxf(g->ending_duration, begin_ending(g, other));
    }
    g->ending_active = 1;
    g->ending_t = 0.0f;
  }
}

// Entry's and song select's music stop as the cover closes, the result's when the next scene is there.
static void choose_music(OtpvGame* g) {
  const int leaving = g->cover == 1;
  g->music = g->screen == OTPV_SCREEN_RESULT             ? OTPV_MUSIC_RESULT
             : g->screen == OTPV_SCREEN_DAN_RESULT       ? (g->dan->result_started ? OTPV_MUSIC_DAN_RESULT : OTPV_MUSIC_NONE)
             : leaving                                   ? OTPV_MUSIC_NONE
             : g->screen == OTPV_SCREEN_ENTRY || g->screen == OTPV_SCREEN_GHOST_SELECT || g->screen == OTPV_SCREEN_ROOM || g->screen == OTPV_SCREEN_REMOTE ? OTPV_MUSIC_ENTRY  // MultiArt.bgm is the same file
             : g->screen == OTPV_SCREEN_SELECT           ? OTPV_MUSIC_SELECT
             : g->screen == OTPV_SCREEN_DAN_SELECT       ? (g->dan->music ? OTPV_MUSIC_DAN_SELECT : OTPV_MUSIC_NONE)
                                                         : OTPV_MUSIC_NONE;
  g->music_muted = 0;
  g->preview_song = -1;
  if (g->music != OTPV_MUSIC_SELECT || (!g->song_count && !in_room(g))) {
    online_preview(NULL);
    return;
  }
  // SongSelectScene.UpdateBgmMute: silent on the board that leaves the scene.
  const WheelBoard* focus = wheel_focus(&g->wheel);
  g->music_muted = focus->kind == WHEEL_BACK && focus->folder < 0;
  const OtpvSongEntry* s = g->preview_of >= 0 ? &g->songs[g->preview_of] : NULL;
  online_preview(s && s->server ? s : NULL);
  if (!s) return;
  if (s->server) {
    if (!online_preview_ready(s, g->preview_path, sizeof g->preview_path, &g->preview_start)) return;
  } else {
    if (!s->ogg_path[0]) return;
    snprintf(g->preview_path, sizeof g->preview_path, "%s", s->ogg_path);
    g->preview_start = s->demo_start;
  }
  g->preview_song = g->preview_of;
}

// PlayerDefaults: what the account has set on the site goes before the device's.
static void read_preferences(OtpvGame* g) {
  const OtpvSettings before = g->own;
  const int asked = online_settings(&g->account, &g->account_version);
  g->own = g->settings;
  if (g->account_version >= 0) {
    const OnlineSettings* a = &g->account;
    if (a->table_courses >= 0) g->own.table_courses = a->table_courses;
    if (a->table_scope >= 0) g->own.table_scope = a->table_scope;
    if (a->timing_display >= 0) g->own.timing_display = a->timing_display;
    if (a->judge_counter >= 0) g->own.judge_counter = a->judge_counter;
    if (a->practice_review >= 0) g->own.practice_review = a->practice_review;
    if (a->has_options) {
      g->own.speed = a->speed;
      g->own.vanish = a->vanish;
      g->own.inverse = a->inverse;
      g->own.random = a->random;
      g->own.neiro = a->neiro >= NEIRO_SETS ? NEIRO_MUTE : a->neiro;
    }
  }
  if (g->own.table_courses != before.table_courses || g->own.table_scope != before.table_scope) g->table_folder = -1;
  const int in_play = g->screen == OTPV_SCREEN_PLAY || g->screen == OTPV_SCREEN_LOADING || g->screen == OTPV_SCREEN_DAN_LOADING;
  const int menu = g->screen == OTPV_SCREEN_ENTRY || g->screen == OTPV_SCREEN_SELECT || g->screen == OTPV_SCREEN_DAN_SELECT;
  if ((!in_play && (asked || g->own.speed != before.speed || g->own.vanish != before.vanish || g->own.inverse != before.inverse ||
                    g->own.random != before.random || g->own.neiro != before.neiro)) ||
      (menu && g->options_played))
    reset_options(g, &g->seats[0]);
}

// OnlineManager.NameFolders, SongDisplay on a change of the language: every title anew, where it is. Neither the lists
// nor the wheel are made again, so that the player stays where they were.
static void follow_language(OtpvGame* g) {
  if (g->lang == lang_now()) return;
  g->lang = lang_now();
  songlib_name_songs(g->songs, g->song_count);
  songlib_name_folders(g->folders, g->folder_count);
  if (g->searching) {
    name_found(g, g->found_folders, g->wheel.folder_count);
    name_offline_servers(g);
  }
  g->titled = -1;
  online_language_changed();
}

void game_update(OtpvGame* g, float dt_sec, double external_song_ms, int use_external_clock,
                 uint32_t pressed) {
  if (title_opened(g)) {  // until then another thread is at online_start
    work_at("the account");
    follow_language(g);
    read_preferences(g);
    take_don(g);
    work_at("the nameplate");
    // Beginning with a plate takes a while, which a page that fades does not have.
    if (g->screen != OTPV_SCREEN_TITLE || title_still(g->title.ms)) plate_update(dt_sec, g->screen);
  }
  const float since = dt_sec;
  if (dt_sec > 0.05f) dt_sec = 0.05f;
  work_at("the rules");
  update_screen(g, dt_sec, external_song_ms, use_external_clock, pressed);
  work_at("the menus' Don");
  drive_menu_don(g, dt_sec);
  work_at("the music");
  choose_music(g);
  if (title_opened(g)) friends_update(g, since);
}

// SongSelectManager.SelectItem, SelectCourse, TapOptionRow: what a tap at (x, y) does.
static void tap(OtpvGame* g, int x, int y) {
  OtpvSeat* const seat = &g->seats[0];
  if (g->cover) return;
  const int on_hints = hints_bar_covers(y) || hints_bar_covers(g->pointer.start_y);  // and not on what is under them
  if (g->screen == OTPV_SCREEN_ENTRY && g->page_card.open) {
    close_page_card(g);
    return;
  }
  if (g->login.open) {  // Entry's, or the rooms'
    login_act(g, login_tap(&g->login, x, y));
    return;
  }
#ifdef OTPV_ROOMS
  if (g->screen == OTPV_SCREEN_ROOM) {
    room_act(g, room_screen_tap(&g->room, x, y));
    return;
  }
  if (g->screen == OTPV_SCREEN_REMOTE) {
    remote_scene_tap(g, x, y);
    return;
  }
  if (remote_result_up(g)) {
    remote_result_tap(g, x, y);
    return;
  }
#endif
  if (g->screen == OTPV_SCREEN_ENTRY && g->overlay.open) {
    settings_act(g, settings_overlay_tap(&g->overlay, &g->settings, x, y));
    return;
  }
  if (g->screen == OTPV_SCREEN_ENTRY) {
    // EntryScene.TapBackground, TapBoard: the open board is picked, another one moved to.
    if (!g->entry_joined) { entry_don(g); return; }
    if (on_hints) return;
    if (!entry_ready(g) || g->entry_shown_at < 0) return;
    for (int i = g->entry_board_count - 1; i >= 0; --i) {
      float at[2];
      entry_board_at(g, i, at);
      const int open = i == g->entry_focus;
      if (fabsf((float)x - 960.0f - at[0]) > (open ? 525.0f : 482.0f) ||
          fabsf((float)y - 535.0f - at[1]) > (open ? 218.0f : 78.5f)) continue;
      if (open) entry_don(g);
      else entry_ka(g, i - g->entry_focus);
      return;
    }
    return;
  }
  if (g->screen == OTPV_SCREEN_RESULT) {
    for (int b = 0; b < board_count(g); ++b) {
      OtpvSeat* const of = &g->seats[board_seat(g, b)];
      const int own = x - (on_right(g, of) ? BOARD_APART : 0);
      if (!of->res_page || abs(y - 904) >= 50 || abs(own - 482) >= 418) continue;
      if (abs(y - 904) < 34 && abs(own - 272) < 192) apply_calibration(g, of, CALIBRATE_AUDIO);
      else if (abs(y - 904) < 34 && abs(own - 692) < 192) apply_calibration(g, of, CALIBRATE_JUDGE);
      return;  // just beside these two
    }
    // ResultPointerControl: the page switch's four parts, with room around them for a finger. For upstream's button
    // there is the rest of the screen.
    for (int b = 0; b < board_count(g); ++b) {
      OtpvSeat* const of = &g->seats[board_seat(g, b)];
      const int at = x - PAGER_X[b];
      if (abs(y - PAGER_Y[b]) >= 48 || abs(at) >= 210) continue;
      if (at < -146) result_page(g, of, !of->res_page, -1);
      else if (at >= 146) result_page(g, of, !of->res_page, 1);
      else result_page(g, of, at >= 0, at >= 0 ? 1 : -1);
      return;
    }
    result_don(g);
    return;
  }
  if (g->screen == OTPV_SCREEN_PLAY) {
    // PauseMenuButton, and PlayScene's own pause button
#ifdef OTPV_ROOMS
    if (has_leave(g)) {
      g->round_leave = !g->intro_curtain && !g->ending_active && room_play_on_leave(x, y);
      return;
    }
#endif
    if (g->paused) pause_act(g, pause_menu_tap(&g->pause, x, y));
    else if (g->song_running && !g->ending_active && (x - 60) * (x - 60) + (y - 36) * (y - 36) < 36 * 36) pause_play(g);
    return;
  }
  if (g->screen == OTPV_SCREEN_DAN_SELECT) dan_tap_select(g, x, y);
  if (g->screen == OTPV_SCREEN_DAN_RESULT) dan_tap_result(g, x, y);
  if (g->screen == OTPV_SCREEN_GHOST_SELECT) ghost_select_tap(g, x, y);
#ifdef OTPV_ROOMS
  if (g->screen == OTPV_SCREEN_SELECT && room_select_tap(g, x, y)) return;
#endif
  if (g->screen != OTPV_SCREEN_SELECT || (!g->song_count && !in_room(g))) return;
  if (g->search.open) {
    search_act(g, search_panel_tap(&g->search, x, y));
    return;
  }
  if (!select_accepts(g)) return;
  if (seat->option_open) {  // whose panel stands over the hints
    option_tap(g, seat, x, y);
    return;
  }
  if (on_hints) return;
  if (g->select_phase == 1) {
    // later boards are drawn over earlier ones
    for (int k = g->wheel.near_count - 1; k >= 0; --k) {
      const int i = g->wheel.near_rows[k];
      const WheelBoard* b = &g->wheel.boards[i];
      if (fabs(x - b->x) > 462 || fabs(y - b->y) > 64 + 94 * b->open) continue;
      if (i == g->wheel.focused) { select_confirm(g, seat); return; }
      int delta = i - g->wheel.focused;
      if (delta > g->wheel.count / 2) delta -= g->wheel.count;
      else if (delta < -g->wheel.count / 2) delta += g->wheel.count;
      sfx(g, OTPV_ACT_SFX_MOVE);
      wheel_navigate(&g->wheel, delta, g->sel_ms);
      return;
    }
    return;
  }
  const OtpvSongEntry* s = &g->songs[g->sel_song];
  if (has_ura_switch(g) && abs(x - 1390) < 125 && abs(y - 803) < 32) {
    toggle_ura_course(g, seat);
    return;
  }
  int target = -3;
  if (abs(x - 440) < 64 && abs(y - 462) < 64) target = -2;
  else if (abs(x - 572) < 64 && abs(y - 462) < 64) target = -1;
  for (int slot = 0; slot < 4; ++slot)
    if (abs(x - (745 + slot * 215)) < 100 && abs(y - 583) < 180) target = slot == 3 && seat->diff_ura ? 4 : slot;
  if (target < -2 || (target >= 0 && course_index(s, target) < 0)) return;
  const int there = seat->diff_focus == target;
  if (!there) focus_course(g, seat, target);
  if (there || target < 0) select_confirm(g, seat);
  else sfx(g, OTPV_ACT_SFX_MOVE);
}

static int swipes_wheel(const OtpvGame* g) {
  return g->screen == OTPV_SCREEN_SELECT && (g->song_count || in_room(g)) && !g->cover && !g->search.open && g->select_phase == 1 &&
         select_accepts(g);
}

static int overlay_takes(const OtpvGame* g) { return g->screen == OTPV_SCREEN_ENTRY && g->overlay.open && !g->cover; }
static int menu_takes(const OtpvGame* g) { return g->screen == OTPV_SCREEN_PLAY && g->paused && g->pause.open && !g->cover; }

// A finger that moves this far drags; up to there it taps where it comes off.
#define DRAG_PX 20
// On Result a tap anywhere leaves, so that there one that rests longer is none.
#define RESULT_TAP_MS 500.0
#define RESULT_SWIPE_PX 60

static int rows_up(const OtpvGame* g) {
#ifdef OTPV_ROOMS
  return remote_result_up(g);
#else
  (void)g;
  return 0;
#endif
}

void game_pointer(OtpvGame* g, OtpvPointer phase, int x, int y) {
  const int dx = x - g->pointer.x, dy = y - g->pointer.y;
  if (phase == OTPV_POINTER_DOWN) {
    memset(&g->pointer, 0, sizeof g->pointer);
    g->pointer.down = 1;
    g->pointer.start_x = g->pointer.x = x;
    g->pointer.start_y = g->pointer.y = y;
    g->pointer.since = g->res_ms;
    if (g->practice.dragging) {  // game_lane_slid's
      g->pointer.spent = 1;
      return;
    }
    if ((g->pointer.lane = lane_drags(g) && on_lane(x, y))) note_lane_touch(g, x, y);
    if (swipes_wheel(g)) g->pointer.spent = wheel_press(&g->wheel);
    if (menu_takes(g)) pause_act(g, pause_menu_press(&g->pause, x, y));
    if (overlay_takes(g)) settings_act(g, settings_overlay_press(&g->overlay, &g->settings, x, y));
    if (g->screen == OTPV_SCREEN_ENTRY && !g->login.open && !g->overlay.open && !g->page_card.open) g->pointer.about = about_at(x, y, online_stars());
    return;
  }
  if (!g->pointer.down) return;  // the scene it came down on is gone
  g->pointer.x = x;
  g->pointer.y = y;
  if (phase == OTPV_POINTER_MOVE && g->pointer.about) return;
  if (phase == OTPV_POINTER_MOVE && pointer_on_lane(g, x, y)) return;
  const int login = g->login.open && !g->cover;
  if (phase == OTPV_POINTER_MOVE) {
    // A slider follows the finger from the first pixel on.
    if (!g->pointer.dragging && !(overlay_takes(g) && g->overlay.grabbed)) {
      const int fx = x - g->pointer.start_x, fy = y - g->pointer.start_y;
      if (fx * fx + fy * fy < DRAG_PX * DRAG_PX) return;
      g->pointer.dragging = 1;
      if (swipes_wheel(g)) wheel_drag_begin(&g->wheel, g->sel_ms);
      return;
    }
    if (menu_takes(g)) pause_menu_drag(&g->pause, dy);
    else if (overlay_takes(g)) settings_act(g, settings_overlay_drag(&g->overlay, &g->settings, x, y, dy));
    else if (swipes_wheel(g)) wheel_drag(&g->wheel, -dy / 135.0, g->sel_ms);
    else if (login) login_act(g, login_drag(&g->login, (float)dx, g->frame_sec));
    else if (g->screen == OTPV_SCREEN_DAN_SELECT && dan_swipes_select(g, g->pointer.start_y)) {
      for (g->pointer.pending -= dx; abs(g->pointer.pending) >= DAN_SWIPE_PX;) {
        const int step = g->pointer.pending > 0 ? 1 : -1;
        g->pointer.pending -= step * DAN_SWIPE_PX;
        dan_swipe_select(g, step);
      }
    }
    else if (g->screen == OTPV_SCREEN_ENTRY && !g->cover && !g->overlay.open && !g->page_card.open) {
      // SwipeRelay: a row for every 120 px dragged, the next one when pulled up.
      for (g->pointer.pending -= dy; abs(g->pointer.pending) >= 120;) {
        const int step = g->pointer.pending > 0 ? 1 : -1;
        g->pointer.pending -= step * 120;
        entry_ka(g, step);
      }
    }
    return;
  }
  g->pointer.down = g->practice.dragging = 0;
  if (g->pointer.about) {  // EntryAbout.Opens, here as a code: the console's browser cannot show the page
    if (!g->cover && g->entry_selected_at < 0 && (int)about_at(x, y, online_stars()) == g->pointer.about) {
      page_card_open(&g->page_card, (AboutPart)g->pointer.about);
      if (g->pointer.about == ABOUT_STARS && modes_show_all(&g->settings)) save_settings(g);  // EntryScene.ShowUnannounced
      sfx(g, OTPV_ACT_SFX_OK);
    }
    return;
  }
  wheel_release(&g->wheel, g->sel_ms);
  pause_menu_release(&g->pause);
  settings_overlay_release(&g->overlay);
  if (login && g->pointer.dragging) login_act(g, login_drag_end(&g->login));
  if (g->screen == OTPV_SCREEN_RESULT && g->rating.open) {
    // PointerRelay.OnPointerClick: the plate it came down on, however far it went on it.
    const int answer = rating_tap(&g->rating, x, y);
    if (!g->cover && answer == rating_tap(&g->rating, g->pointer.start_x, g->pointer.start_y) && rating_listens(g, g->pointer.since))
      result_rated(g, answer);
    return;
  }
  if (g->screen == OTPV_SCREEN_RESULT) {
    if (g->pointer.spent) return;
    // ResultPointerControl.OnPointerUp, not only on the board (SwipeArea): sideways it turns the page. What is
    // neither that nor a tap does nothing.
    const int mx = x - g->pointer.start_x, my = y - g->pointer.start_y;
    if (abs(mx) >= RESULT_SWIPE_PX && abs(mx) > abs(my) * 1.25f && !rows_up(g)) {
      OtpvSeat* const of = &g->seats[board_seat(g, board_count(g) == 2 && g->pointer.start_x >= (482 + 1438) / 2)];  // the nearer SwipeArea's
      result_page(g, of, !of->res_page, mx < 0 ? 1 : -1);
    }
    if (mx * mx + my * my >= DRAG_PX * DRAG_PX || g->res_ms - g->pointer.since > RESULT_TAP_MS) return;
  }
  if (!g->pointer.dragging && !g->pointer.spent) tap(g, x, y);
}

// ================================================================ RENDERING
//
// Every screen is composed from the OTPlayNijiiroSkin pictures (the skin OurTaikoPlay ships as
// its DefaultSkin submodule) with OurTaikoPlay's 1920x1080 design coordinates: x*0.5 and
// y*0.5+2 map the design onto the Vita's 960x544 display.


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
  if (t < TEXT_STRETCH_SEC) return 10.0f - 2.0f * floorf((t - 0.05f) / 0.01657f);
  return 0.0f;
}

static const SpriteRect* note_sprite(const char* name) {
  for (unsigned i = 0; i < sizeof(NOTE_SPRITES) / sizeof(NOTE_SPRITES[0]); ++i) {
    if (strcmp(NOTE_SPRITES[i].name, name) == 0) return &NOTE_SPRITES[i];
  }
  return NULL;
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

// One of a sheet's pictures that lie edge to edge, without the half texel around it where a read takes in its neighbours.
static void cel_uv(const char* rel, float sx, float sy, float sw, float sh, float x, float y, float w, float h,
                   uint32_t tint) {
  const float ex = 0.5f * w / sw, ey = 0.5f * h / sh;
  dtex_uv(rel, sx + 0.5f, sy + 0.5f, sw - 1.0f, sh - 1.0f, x + ex, y + ey, w - 2.0f * ex, h - 2.0f * ey, tint);
}

// One picture of a sheet that skin.c keeps without its empty borders, placed as the whole of it.
static void trimmed_cel(const char* rel, int column, int row, float x, float y, float w, float h, uint32_t tint) {
  const SkinTrim* t = skin_trim(rel);
  const float sx = w / (float)t->cell_w, sy = h / (float)t->cell_h;
  dtex_uv(rel, (float)(column * t->w), (float)(row * t->h), (float)t->w, (float)t->h, x + (float)t->x * sx, y + (float)t->y * sy,
          (float)t->w * sx, (float)t->h * sy, tint);
}

// A part of a sheet `w` wide (below zero: mirrored) and `h` tall, turned by `degrees` anticlockwise about the
// point (px, py), which is `pu` of the way across it and halfway up.
static void turned_uv(const char* rel, float sx, float sy, float sw, float sh, float px, float py, float w,
                      float h, float pu, float degrees, uint32_t tint) {
  GfxTexture* t = skin_get(rel);
  if (!t) return;
  if (degrees == 0.0f && w > 0.0f) {
    gfx_texture_draw_uv(t, sx, sy, sw, sh, DSX(px - pu * w), DSY(py - h * 0.5f), DSW(w), DSH(h), tint);
    return;
  }
  const float cs = cosf(degrees * 0.0174532924f), sn = sinf(degrees * 0.0174532924f);
  float xy[8], uv[8];
  for (int k = 0; k < 4; ++k) {
    const float u = k == 1 || k == 2, v = k >= 2;
    const float lx = (u - pu) * w, ly = (0.5f - v) * h;
    xy[2 * k] = DSX(px + lx * cs - ly * sn);
    xy[2 * k + 1] = DSY(py - lx * sn - ly * cs);
    uv[2 * k] = sx + u * sw;
    uv[2 * k + 1] = sy + v * sh;
  }
  gfx_texture_draw_quad(t, xy, uv, tint);
}

static void atlas_sprite(const char* sheet, const char* name, float x, float y, uint32_t tint) {
  const SpriteRect* r = note_sprite(name);
  if (!r) return;
  dtex_uv(sheet, r->x, r->y, r->w, r->h, x, y, r->w, r->h, tint);
}

// ---------------------------------------------------------------- Entry
static float anim_curve(const float (*pts)[2], int count, float t);
const char* visible_subtitle(const char* s) {
  return s && ((s[0]=='-' && s[1]=='-') || (s[0]=='+' && s[1]=='+')) ? s+2 : s;
}
const char* player_tag_name(const OtpvGame* g) { return g->player_name[0] ? g->player_name : "Don-chan"; }
void player_tag(const OtpvGame* g, float x, float y, float alpha) { plate_draw(player_tag_name(g), x, y, alpha); }
// ---------------------------------------------------------------- Song Select
void sel_uv(const char* rel, float u0, float v0, float u1, float v1, float x, float y,
                   float w, float h, uint32_t tint) {
  GfxTexture* t = skin_get(rel);
  if (!t) return;
  const float tw = (float)gfx_texture_width(t), th = (float)gfx_texture_height(t);
  gfx_texture_draw_uv(t, u0 * tw, v0 * th, (u1 - u0) * tw, (v1 - v0) * th, DSX(x), DSY(y),
                      DSW(w), DSH(h), tint);
}

void sel_tex(const char* rel, float x, float y, float w, float h, uint32_t tint) {
  sel_uv(rel, 0.0f, 0.0f, 1.0f, 1.0f, x, y, w, h, tint);
}

void sel_text_c(float cx, float cy, float size, uint32_t col, int outline, const char* s) {
  text_draw(DSX(cx) - text_width(size * 0.5f, s) * 0.5f, DSY(cy), size * 0.5f, col, outline, s);
}

void sel_text_fit(float cx, float cy, float size, float max_w, uint32_t col, int outline, const char* s) {
  const float w = sel_text_width(size, s);
  if (w > max_w) size *= max_w / w;
  sel_text_c(cx, cy, size, col, outline, s);
}

float sel_text_width(float size, const char* s) { return text_width(size, s); }

uint32_t white_a(float a) {
  return OTPV_RGBA(255, 255, 255, (uint32_t)(fmaxf(0.0f, fminf(1.0f, a)) * 255.0f + 0.5f));
}
uint32_t with_alpha(uint32_t c, float a) {
  return (c & 0xFFFFFFu) | ((uint32_t)((float)(c >> 24) * fmaxf(0.0f, fminf(1.0f, a)) + 0.5f) << 24);
}

void sel_nineslice(const char* rel, float x, float y, float w, float h, float border,
                   float tw, float th, uint32_t tint) {
  sel_sliced(rel, x, y, w, h, (SliceBorder){border, border, border, border}, tw, th, tint);
}

void sel_sliced(const char* rel, float x, float y, float w, float h, SliceBorder b, float tw, float th, uint32_t tint) {
  GfxTexture* t = skin_get(rel);
  if (!t) return;
  const float W = (float)gfx_texture_width(t), H = (float)gfx_texture_height(t);
  // Image.GetAdjustedBorders: where the two do not fit, they are drawn narrower.
  const float kx = fminf(1.0f, w / (b.left + b.right)), ky = fminf(1.0f, h / (b.top + b.bottom));
  const float xs[4] = {x, x + b.left * kx, x + w - b.right * kx, x + w};
  const float ys[4] = {y, y + b.top * ky, y + h - b.bottom * ky, y + h};
  const float us[4] = {0.0f, b.left / tw, 1.0f - b.right / tw, 1.0f};
  const float vs[4] = {0.0f, b.top / th, 1.0f - b.bottom / th, 1.0f};
  for (int cy = 0; cy < 3; ++cy) {
    for (int cx = 0; cx < 3; ++cx) {
      const float qw = xs[cx + 1] - xs[cx], qh = ys[cy + 1] - ys[cy];
      if (qw <= 0.0f || qh <= 0.0f) continue;
      gfx_texture_draw_uv(t, us[cx] * W, vs[cy] * H, (us[cx + 1] - us[cx]) * W,
                          (vs[cy + 1] - vs[cy]) * H, DSX(xs[cx]), DSY(ys[cy]), DSW(qw), DSH(qh),
                          tint);
    }
  }
}

// A panel stretched between its top and bottom borders, all in design px.
void sel_vslice(const char* rel, float x, float y, float w, float h, float border,
                       float design_h, uint32_t tint) {
  GfxTexture* t = skin_get(rel);
  if (!t || design_h <= 0.0f) return;
  const float W = (float)gfx_texture_width(t), H = (float)gfx_texture_height(t);
  const float b = border * (H / design_h);
  const float ys[4] = {DSY(y), DSY(y + border), DSY(y + h - border), DSY(y + h)};
  gfx_texture_draw_uv(t, 0.0f, 0.0f, W, b, DSX(x), ys[0], DSW(w), ys[1] - ys[0], tint);
  if (ys[2] > ys[1])
    gfx_texture_draw_uv(t, 0.0f, b, W, H - b * 2.0f, DSX(x), ys[1], DSW(w), ys[2] - ys[1], tint);
  gfx_texture_draw_uv(t, 0.0f, H - b, W, b, DSX(x), ys[2], DSW(w), ys[3] - ys[2], tint);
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

// score_number's digits (56x64 cells), `height` tall and 30/64 of it apart: right-aligned at x
// (JudgeCounterView.PlaceDigit), or about x.
static void score_digits(int value, float x, float cy, float height, int centred, uint32_t tint) {
  GfxTexture* nums = skin_get("game/lane/score_number.png");
  if (!nums) return;
  char buf[16];
  const int n = snprintf(buf, sizeof buf, "%d", value);
  const float w = 56.0f * height / 64.0f, pitch = height * 30.0f / 64.0f;
  const float cw = (float)gfx_texture_width(nums) / 10.0f, ch = (float)gfx_texture_height(nums);
  const float first = centred ? x - (float)(n - 1) * 0.5f * pitch - w * 0.5f : x - w - (float)(n - 1) * pitch;
  for (int k = 0; k < n; ++k)
    gfx_texture_draw_uv(nums, (float)(buf[k] - '0') * cw, 0.0f, cw, ch, DSX(first + (float)k * pitch),
                        DSY(cy - height * 0.5f), DSW(w), DSH(height), tint);
}

// ScoreTableView: what the folder's songs have on their Oni and Ura courses.
static void draw_score_table(const OtpvGame* g) {
  GfxTexture* sheet = skin_get("song_select/score_table/score_table.png");
  if (!sheet || g->table_folder < 0 || g->table_alpha <= 0) return;
  const float sx = (float)gfx_texture_width(sheet) / 1924.0f;
  const float sy = (float)gfx_texture_height(sheet) / 852.0f;
  const float bx = 26.0f, by = 317.0f;
  const uint32_t tint = white_a(g->table_alpha);
  // the sheet's sixth board: Oni and Ura
  gfx_texture_draw_uv(sheet, 1282.0f * sx, 378.0f * sy, 636.0f * sx, 372.0f * sy, DSX(bx), DSY(by),
                      DSW(318.0f), DSH(186.0f), tint);
  // two sparkles, then the ten marks
  static const float at[12][3] = {
      {10, 197, 22}, {10, 250, 51}, {0, 224, 36}, {1, 39, 74}, {2, 132, 74}, {3, 225, 72},
      {4, 39, 111}, {5, 131, 112}, {6, 224, 112}, {7, 39, 149}, {8, 132, 149}, {9, 224, 149}};
  for (int i = 0; i < 12; ++i)
    gfx_texture_draw_uv(sheet, (2.0f + 100.0f * at[i][0]) * sx, 754.0f * sy, 96.0f * sx, 96.0f * sy,
                        DSX(bx + at[i][1] - 24.0f), DSY(by + at[i][2] - 24.0f), DSW(48.0f), DSH(48.0f), tint);
  static const float col_x[3] = {82.5f, 173.5f, 272.5f};
  static const float row_y[4] = {34.0f, 73.0f, 111.0f, 154.5f};
  static const int cells[10][2] = {{2, 0}, {0, 1}, {1, 1}, {2, 1}, {0, 2},
                                   {1, 2}, {2, 2}, {0, 3}, {1, 3}, {2, 3}};
  for (int i = 0; i < 10; ++i)
    score_digits(g->table_counts[i], bx + col_x[cells[i][0]], by + row_y[cells[i][1]], 30.0f, 1, tint);
}

// One frame of a flip-book whose picture has its top left at (x, y).
static void draw_cell(const OtpvCells* book, int frame, float x, float y, float alpha) {
  const int k = book->order[frame] % (book->columns * book->rows);
  char path[80];
  snprintf(path, sizeof path, book->sheets, cell_sheet(book, frame));
  dtex_uv(path, (float)(k % book->columns) * book->pitch_x + 1, (float)(k / book->columns) * book->pitch_y + 1,
          book->cell_w, book->cell_h, x + book->x, y + book->y, book->w, book->h, white_a(alpha));
}

// The course whose crown (or rank) a board shows: the highest that has one.
static const OtpvCourseInfo* best_course(const OtpvSongEntry* s, int rank) {
  const OtpvCourseInfo* best = NULL;
  for (int i = 0; i < s->num_courses; ++i) {
    const OtpvCourseInfo* c = &s->courses[i];
    if ((rank ? c->best_rank : c->best_crown) > 0 && c->course_id <= 4 && (!best || c->course_id > best->course_id))
      best = c;
  }
  return best;
}

static void draw_rank_icon(int rank, float cx, float cy, float size, float alpha) {
  if (rank < 1 || rank > 7) return;
  char path[64];
  snprintf(path, sizeof path, "game/rank_result_anim/s%d.png", 72 + 2 * rank);
  sel_tex(path, cx - size * 0.5f, cy - size * 0.5f, size, size, white_a(alpha));
}

// SongBoard.prefab's course plates, at the board's middle (cx, y).
static void draw_plates(const OtpvGame* g, const OtpvSongEntry* s, float cx, float y, float alpha) {
  if (alpha <= 0) return;
  int columns = 0;
  for (int id = 0; id < 3; ++id) columns += course_index(s, id) >= 0;
  const int oni = course_index(s, 3), ura = course_index(s, 4);
  columns += oni >= 0 || ura >= 0;
  const float loop = 10.0f + (float)fmod(g->sel_ms * 0.06, 180.0);
  int column = 0;
  for (int id = 0; id <= 4; ++id) {
    const int i = course_index(s, id);
    if (i < 0) continue;
    const OtpvCourseInfo* c = &s->courses[i];
    float a = alpha;
    if (oni >= 0 && ura >= 0 && id >= 3)
      a *= lumen_sample(id == 3 ? &otpv_ura_oni_a : &otpv_ura_ura_a, loop, 1.0f);
    const float x = cx + ((float)column - (float)(columns - 1) * 0.5f) * 182.0f, py = y + 75.0f;
    if (id < 3) ++column;
    if (a <= 0.002f) continue;
    const uint32_t tint = white_a(a);
    char path[80];
    snprintf(path, sizeof path, "song_select/yellow_box/frame_score/%d.png", id);
    sel_tex(path, x - 92, py - 48, 184, 96, tint);
    snprintf(path, sizeof path, "song_select/yellow_box/star/%d.png", id);
    sel_tex(path, x + 7, py - 20, 40, 40, tint);
    snprintf(path, sizeof path, "song_select/yellow_box/level_number/%d.png", id * 11 + course_level(c) - 1);
    sel_tex(path, x + 37, py - 24, 48, 48, tint);
    if (c->has_branch) sel_tex("song_select/yellow_box/branch_indicator.png", x - 89, py - 43, 40, 40, tint);
    sel_text_fit(x - 42, py + 30, 18, 84, tint, 1, trc(COURSE_NAMES[id]));
  }
}

// CourseSelect.Enso's course cards (FillCard). While the Ura column turns, only its card stays.
static void draw_course_card(const OtpvSongEntry* s, int id, float x, int changing, float alpha) {
  char path[80];
  const int i = course_index(s, id);
  snprintf(path, sizeof path, "song_select/diff_select/difficulty_bar/%d.png", id);
  sel_tex(path, x - 100, 403, 200, 360, white_a(i >= 0 ? alpha : alpha * 0.4f));
  if (i < 0) return;
  const OtpvCourseInfo* c = &s->courses[i];
  const uint32_t tint = white_a(alpha);
  sel_text_fit(x, 632, 34, 174, tint, 1, trc(COURSE_NAMES[id]));
  if (changing) return;
  snprintf(path, sizeof path, "song_select/diff_select/difficulty_crown/%d.png", c->best_crown < 0 || c->best_crown > 3 ? 0 : c->best_crown);
  sel_tex(path, x - 78, 425, 40, 40, tint);
  draw_rank_icon(c->best_rank, x - 20, 445, 40, alpha);
  const int level = course_level(c);
  sel_uv("song_select/diff_select/difficulty_star.png", 0, 0, 1.f / 12, 1, x - 40, 649, 56, 40, tint);
  sel_uv("song_select/diff_select/difficulty_star.png", level / 12.f, 0, (level + 1) / 12.f, 1, x - 4, 651, 56, 40, tint);
  sel_tex("song_select/diff_select/ura_oni_plate.png", x - 86, 687, 172, 24, tint);
  for (int k = 0; k < level && k < 10; ++k)
    sel_tex("song_select/diff_select/disable.png", x - 79 + (float)k * 15, 687, 24, 24, tint);
  if (c->has_branch) sel_tex("song_select/yellow_box/branch_indicator_diff.png", x - 20, 707, 40, 40, tint);
}

static float option_slide_in_ms(float ms) {
  // OptionMenu.SlideIn: 548 px in 333.33 ms through a 75 px overshoot.
  const float dur = 333.33f, peak_ms = dur * 0.7368f, peak = 548.0f + 75.0f;
  if (ms <= 0.0f) return 0.0f;
  if (ms < peak_ms) return peak * ms / peak_ms;
  if (ms < dur) return peak + (548.0f - peak) * (ms - peak_ms) / (dur - peak_ms);
  return 548.0f;
}

// OptionMenu.SlideOut: how far the panel has dropped from its rest.
static float option_slide_out_ms(float ms) {
  const float dur = 333.33f, peak_ms = dur * 0.2105f;
  if (ms <= 0.0f) return 0.0f;
  if (ms < peak_ms) return -75.0f * ms / peak_ms;
  if (ms < dur) return -75.0f + 623.0f * (ms - peak_ms) / (dur - peak_ms);
  return 548.0f;
}

static void option_text_left(float x, float cy, float size, float max_w, uint32_t col, const char* s) {
  const float w = sel_text_width(size, s);
  text_draw(DSX(x), DSY(cy), (w > max_w ? size * max_w / w : size) * 0.5f, col, 1, s);
}

static const char* option_badge_path(const OtpvSeat* seat, int row) {
  // PlayOptions.Badges / OptionPanel.Icon: only modified options carry a badge.
  if (row == 0) return seat->auto_play ? "song_select/modifier/mod_auto.png" : NULL;
  if (row == 1 && seat->opt_speed > 10) {
    switch (seat->opt_speed) {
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
  if (row == 2) return seat->opt_display ? "song_select/modifier/mod_doron.png" : NULL;
  if (row == 3) return seat->opt_inverse ? "song_select/modifier/mod_abekobe.png" : NULL;
  if (row == 4) {
    if (seat->opt_random == 2) return "song_select/modifier/mod_detarame.png";
    if (seat->opt_random == 1) return "song_select/modifier/mod_kimagure.png";
  }
  return NULL;
}

void draw_option_panel(const OtpvGame* g, const OtpvSeat* seat) {
  // PlayOptions.prefab: root 1920x1080; Board (0,-532); Top at (215,-269) 420x538,
  // so at rest the panel spans design x=5..425, y=532..1070 (left edge of the screen).
  const float ms = seat->option_timer * 1000.0f;
  const float py = seat->option_closing ? 532.0f + option_slide_out_ms(ms) : 1080.0f - option_slide_in_ms(ms);
  dtex_r("song_select/modifier/top.png", 5.0f, py, 420.0f, 538.0f);
  dtex_r("song_select/modifier/1p.png", 32.0f, py + 17.0f, 64.0f, 64.0f);
  sel_text_fit(215.0f, py + 49.0f, 32.0f, 330.0f, WHITE, 1, tr("演奏选项"));
  static const char* const names[7] = {N_("自动"), N_("速度"), N_("隐身"), N_("反转"),
                                       N_("随机"), N_("跳过演奏"), N_("音色")};
  static const float row_y[7] = {114.0f, 175.0f, 236.0f, 297.0f, 358.0f, 419.0f, 480.0f};
  char val[32];
  // option_cursor.txt: 60-frame pulse 1.0 -> 0.1992 -> 1.0.
  const float opt_f = (float)fmod(g->sel_ms * 0.06, 60.0);
  const float opt_pulse = opt_f < 29.0f ? (1.0f - (1.0f - 0.1992f) * (opt_f / 29.0f))
                                        : (0.1992f + (1.0f - 0.1992f) * fminf(1.0f, (opt_f - 29.0f) / 30.0f));
  const float nt = seat->opt_nudge_timer > 0.0f ? (1.0f - seat->opt_nudge_timer / 0.25f) : 1.0f;
  const float nudge = seat->opt_nudge_timer > 0.0f ? 5.0f * (1.0f - nt * (2.0f - nt)) : 0.0f;
  for (int row = 0; row < 7; ++row) {
    const float cy = py + row_y[row];
    sel_tex("song_select/modifier/mod_bg.png", 31.0f, cy - 28.0f, 368.0f, 56.0f, WHITE);
    if (option_greyed(g, row)) {
      sel_tex("song_select/modifier/mod_bg_highlight.png", 31.0f, cy - 28.0f, 368.0f, 56.0f, OTPV_RGB(166, 168, 171));
    } else if (row == seat->option_row) {
      sel_tex("song_select/modifier/mod_bg_highlight.png", 31.0f, cy - 28.0f, 368.0f, 56.0f,
              OTPV_RGBA(255, 255, 255, (uint32_t)(opt_pulse * 255.0f)));
    }
    const char* badge = option_badge_path(seat, row);
    if (badge) dtex_r(badge, 165.0f, cy - 20.0f, 40.0f, 40.0f);
    option_text_left(44.0f, cy, 26.0f, row < 5 ? 118.0f : 158.0f, WHITE, tr(names[row]));  // up to the badge, the box
    // Draw mod_box first (yellow tint when off-default), then arrows on current row (OptionPanel.cs).
    const int changed = (row == 0 && seat->auto_play) || (row == 1 && seat->opt_speed != 10) ||
                        (row == 2 && seat->opt_display) || (row == 3 && seat->opt_inverse) ||
                        (row == 4 && seat->opt_random) || (row == 6 && seat->opt_neiro);
    sel_tex("song_select/modifier/mod_box.png", 208.0f, cy - 20.0f, 184.0f, 40.0f,
            changed ? OTPV_RGB(255, 255, 0) : WHITE);
    if (row == seat->option_row) {
      const float la_dx = seat->opt_nudge_dir < 0 ? -nudge : 0.0f;
      const float ra_dx = seat->opt_nudge_dir > 0 ? nudge : 0.0f;
      dtex_r("song_select/modifier/blue_arrow.png", 214.0f + la_dx, cy - 16.0f, 32.0f, 32.0f);
      sel_flip("song_select/modifier/blue_arrow.png", 354.0f + ra_dx, cy - 16.0f, 32.0f, 32.0f, 1, WHITE);
    }
    val[0] = '\0';
    switch (row) {
      case 0: snprintf(val, sizeof val, "%s", option_on(seat->auto_play)); break;
      case 1: snprintf(val, sizeof val, "%.1f", (seat->opt_speed > 0 ? seat->opt_speed : 10) / 10.0); break;
      case 2: snprintf(val, sizeof val, "%s", option_on(seat->opt_display)); break;
      case 3: snprintf(val, sizeof val, "%s", option_on(seat->opt_inverse)); break;
      case 4: snprintf(val, sizeof val, "%s", option_random(seat->opt_random)); break;
      case 5: snprintf(val, sizeof val, "%s", option_on(0)); break;
      case 6: snprintf(val, sizeof val, "%s", settings_neiro_name(seat->opt_neiro)); break;
    }
    sel_text_fit(300.0f, cy, 26.0f, 170.0f, WHITE, 1, val);
    if (option_greyed(g, row))  // the greyed row's scrim, over everything on it
      gfx_rect(DSX(31.0f), DSY(cy - 28.0f), DSW(368.0f), DSH(56.0f), OTPV_RGBA(0, 0, 0, 128));
  }
}

// SongSelectScene.DrawBackground: 2880 px strips, 1920 px per 15 s; a new genre fades in over 200 ms.
static void draw_select_background(const OtpvGame* g) {
  const float move = (float)(fmod(g->sel_ms, 15000.0) / 15000.0 * 1920.0);
  const float change = (float)fmin(1.0, (g->sel_ms - g->strip_at) / 200.0);
  for (int i = change >= 1.0f; i < 2; ++i) {
    char path[64];
    strip_path(i ? g->strip : g->strip_from, path);
    GfxTexture* strip = skin_get(path);
    if (!strip) continue;
    // The strip is 2880 long and moves by up to 1920: a second one follows it (backgroundTiles).
    const float w = (float)gfx_texture_width(strip), h = (float)gfx_texture_height(strip);
    const float from = move * h / 1080.0f, first = fminf(w - from, 1920.0f * h / 1080.0f);
    const float x = first * 540.0f / h;
    gfx_texture_draw_uv(strip, from, 0, first, h, 0, 2, x, 540, white_a(i ? change : 1.0f));
    if (x < 960) gfx_texture_draw_uv(strip, 0, 0, (960 - x) * h / 540.0f, h, x, 2, 960 - x, 540, white_a(i ? change : 1.0f));
  }
}

static float panel_height(const WheelBoard* b) { return 164.0f + 188.0f * (float)b->open; }

static void draw_board_glow(const OtpvGame* g, const WheelBoard* b) {
  if (b->open <= 0) return;
  const float pulse = lumen_sample(&otpv_glow_a, (float)fmod(g->sel_ms * 0.06, 60.0), 1.0f);
  const float h = panel_height(b) + 48.0f;
  sel_vslice("song_select/box/bar_genre_overlay.png", (float)b->x - 512.0f, (float)b->y - h * 0.5f, 1024.0f, h,
             80.0f, 400.0f, white_a((float)b->open * pulse * (float)b->alpha));
}

static void draw_board_panel(const char* rel, const WheelBoard* b, float alpha) {
  const float h = panel_height(b);
  sel_vslice(rel, (float)b->x - 480.0f, (float)b->y - h * 0.5f, 960.0f, h, 56.0f, 352.0f, white_a(alpha));
}

static void draw_song_board(const OtpvGame* g, const WheelBoard* b) {
  const OtpvSongEntry* s = &g->songs[b->song];
  const float x = (float)b->x, y = (float)b->y, open = (float)b->open, alpha = (float)b->alpha;
  char path[80];
  draw_board_glow(g, b);
  snprintf(path, sizeof path, "song_select/box/bar_genre/%d.png", b->genre);
  draw_board_panel(path, b, alpha);
  const float info = b->frame >= 0 ? lumen_sample(&otpv_sb_info_a, (float)b->frame, 0.0f) : 0.0f;
  draw_plates(g, s, x, y, info * alpha);
  // crown and rank: the highest course's, rising and growing as the board opens
  const float fade = (open > 0 ? info : 1.0f) * alpha, scale = 0.75f + 0.25f * open;
  const OtpvCourseInfo* crowned = best_course(s, 0);
  if (crowned && fade > 0) {
    const char* dir = crowned->best_crown >= 3 ? "crown_dfc" : crowned->best_crown == 2 ? "crown_fc" : "crown_clear";
    snprintf(path, sizeof path, "song_select/yellow_box/%s/%d.png", dir, crowned->course_id);
    const float size = 72.0f * scale;
    sel_tex(path, x - 425.0f - size * 0.5f, y - 27.0f - 87.0f * open - size * 0.5f, size, size, white_a(fade));
  }
  const OtpvCourseInfo* ranked = best_course(s, 1);
  if (ranked) draw_rank_icon(ranked->best_rank, x - 425.0f, y + 27.0f - 69.0f * open, 72.0f * scale, fade);
  sel_text_fit(x, y - 70.0f * open, 42, title_room(g, b), white_a(alpha), 1, s->title);
  if (info > 0) sel_text_fit(x, y - 28.0f, 24, 860, white_a(info * alpha), 1, visible_subtitle(s->subtitle));
#ifdef OTPV_ROOMS
  room_select_draw_pick(g, b);
#endif
}

// SongSelectScene.DrawFolderCover: a playlist's picture fills the open board inside its frame, cropped to cover it
// whatever its proportions. FolderBoardView.coverMask is folder_graphic itself, 24 smaller than the board: EDGE is
// where that picture begins, rows from its top or bottom and columns from its left or right.
static void draw_folder_cover(const GfxTexture* tex, const WheelBoard* b, float alpha) {
  static const float EDGE[][2] = {{12, 42}, {15, 30}, {18, 24}, {21, 20}, {24, 17}, {27, 15}, {30, 13}, {33, 11}, {36, 10}, {39, 9}, {42, 8}, {48, 7}};
  enum { ROWS = sizeof EDGE / sizeof *EDGE };
  const float w = 960.0f - 24.0f, h = panel_height(b) - 24.0f;
  const float tw = (float)gfx_texture_width(tex), th = (float)gfx_texture_height(tex);
  const float scale = fmaxf(w / tw, h / th);
  float xy[(2 * ROWS - 1) * 12], uv[(2 * ROWS - 1) * 12];
  int n = 0;
  float from_y = 0, from_x = 0;
  for (int i = 0; i < 2 * ROWS; ++i) {
    const float* const e = EDGE[i < ROWS ? i : 2 * ROWS - 1 - i];
    const float y = i < ROWS ? e[0] - h * 0.5f : h * 0.5f - (e[0] - 4.0f), x = w * 0.5f - e[1] * w / 960.0f;
    if (i) {
      const float at[6][2] = {{-from_x, from_y}, {from_x, from_y}, {x, y}, {-from_x, from_y}, {x, y}, {-x, y}};
      for (int k = 0; k < 6; ++k, n += 2) {
        xy[n] = ((float)b->x + at[k][0]) * 0.5f;
        xy[n + 1] = ((float)b->y + at[k][1]) * 0.5f + 2.0f;
        uv[n] = tw * 0.5f + at[k][0] / scale;
        uv[n + 1] = th * 0.5f + at[k][1] / scale;
      }
    }
    from_x = x;
    from_y = y;
  }
  gfx_texture_draw_tris(tex, xy, uv, n / 2, white_a(alpha));
}

static void draw_folder_board(const OtpvGame* g, const WheelBoard* b) {
  const float x = (float)b->x, y = (float)b->y, open = (float)b->open, alpha = (float)b->alpha;
  const float intro = b->frame >= 0 ? lumen_sample(&otpv_fb_intro_a, (float)b->frame, 0.0f) : 0.0f;
  char path[80];
  draw_board_glow(g, b);
  if (b->kind == WHEEL_BACK) {
    draw_board_panel("song_select/box/bar_genre_back.png", b, alpha);
    sel_text_fit(x, y, 42, 860, white_a(alpha), 1, trc(BACK_TITLE));
    return;
  }
  const char *title = "", *line = NULL;
  char text[256];
  if (b->kind == WHEEL_RANDOM) {
    draw_board_panel("song_select/box/bar_random.png", b, alpha);
    title = random_title(g, b, text);
    if (intro > 0) sel_text_fit(x, y + 49.0f * open, 32, 860, white_a(intro * alpha), 1, text);
  } else {
    if (b->kind == WHEEL_SEARCH) {
      title = tr(SEARCH_TITLE);
      search_line(g, b->folder >= 0 ? b->folder : g->searching ? g->search_scope : -1, text);
      line = text;
    } else {
      title = g->wheel.folders[b->folder].title;
      line = source_line(&g->wheel, b->folder);
    }
    // folder_graphic, the closed look fading out over it, and the two characters sliding in
    if (open > 0) {
      snprintf(path, sizeof path, "song_select/box/folder_graphic/%d.png", b->genre);
      draw_board_panel(path, b, alpha);
      GfxTexture* const cover = b->kind == WHEEL_FOLDER ? folder_cover(&g->wheel.folders[b->folder], NULL) : NULL;
      if (cover) draw_folder_cover(cover, b, alpha);
    }
    snprintf(path, sizeof path, "song_select/box/bar_genre/%d.png", b->genre);
    if (open < 1) draw_board_panel(path, b, (1.0f - open) * alpha);
    const float a = b->frame >= 0 ? lumen_sample(&otpv_fb_chara_a, (float)b->frame, 0.0f) * alpha : 0.0f;
    if (a > 0) {
      const float tx = lumen_sample(&otpv_fb_chara_tx, (float)b->frame, -340.0f);
      snprintf(path, sizeof path, "song_select/box/box_chara/%d.png", b->genre < 9 ? b->genre : 9);
      sel_uv(path, 0.0f, 0, 0.5f, 1, x - 480.0f + (450.0f + tx) - 480.0f, y - 240.0f, 960, 480, white_a(a));
      sel_uv(path, 0.5f, 0, 1.0f, 1, x + 480.0f - (450.0f + tx) - 480.0f, y - 240.0f, 960, 480, white_a(a));
    }
  }
  sel_text_fit(x, y - 94.0f * open, 42, title_room(g, b), white_a(alpha), 1, title);
#ifdef OTPV_ROOMS
  room_select_draw_pick(g, b);
#endif
  if (line && intro > 0) sel_text_fit(x, y + 49.0f * open, 32, 790, white_a(intro * alpha), 1, line);
}

// BoardBalloons: how many songs a folder holds, who charted a song, on the open board's top edge.
static void draw_board_balloon(const OtpvGame* g, const WheelBoard* b) {
  if (b->frame < 0) return;
  char text[160];
  float alpha = (float)b->alpha;
  if (b->kind == WHEEL_SONG && g->songs[b->song].maker[0]) {
    snprintf(text, sizeof text, tr("谱师：%s"), g->songs[b->song].maker);
    alpha *= lumen_sample(&otpv_sb_info_a, (float)b->frame, 0.0f);
  } else if (b->kind == WHEEL_FOLDER && wheel_folder_songs(&g->wheel, b->folder) > 0) {
    snprintf(text, sizeof text, tr("全 %d 曲"), wheel_folder_songs(&g->wheel, b->folder));
    alpha *= lumen_sample(&otpv_fb_intro_a, (float)b->frame, 0.0f);
  } else {
    return;
  }
  if (alpha <= 0.001f) return;
  const float cy = (float)b->y - panel_height(b) * 0.5f + 18.0f - 43.0f;
  sel_tex("song_select/box/song_count_balloon.png", (float)b->x - 432.0f, cy - 72.0f, 864, 144, white_a(alpha));
  sel_text_fit((float)b->x, cy, 40, 780, white_a(alpha), 1, text);
}

static void draw_jacket(const OtpvGame* g) {
  if (g->jacket_shown < 0 || g->jacket_alpha <= 0) return;
  const OtpvSongEntry* s = &g->songs[g->jacket_shown];
  GfxTexture* cover = song_cover(s);
  if (!cover) return;
  // SongJacketView: longest side 288 about (1740,430), an 8 px white border and a 6 px black edge
  const float cw = (float)gfx_texture_width(cover), ch = (float)gfx_texture_height(cover);
  const float fit = 288.0f / fmaxf(1.0f, fmaxf(cw, ch)), w = cw * fit, h = ch * fit, a = g->jacket_alpha;
  gfx_round_rect(DSX(1726.0f - w * 0.5f), DSY(416.0f - h * 0.5f), DSW(w + 28.0f), DSH(h + 28.0f), DSW(18.0f),
                 with_alpha(OTPV_RGB(0, 0, 0), a));
  gfx_round_rect(DSX(1732.0f - w * 0.5f), DSY(422.0f - h * 0.5f), DSW(w + 16.0f), DSH(h + 16.0f), DSW(12.0f), white_a(a));
  gfx_texture_draw(cover, DSX(1740.0f - w * 0.5f), DSY(430.0f - h * 0.5f), DSW(w), DSH(h), white_a(a));
}

static const char* const BEST_LABELS[4] = {"良", "可", "不可",  // lang: keep, as the panel beside the lane
                                           NC_("panel", "连打")};
#define BEST_SCALE 0.8806818f  // JudgeCounterBestScore.prefab, at (0,106) in the panel
static void best_score_ahead(void) {
  fit_ahead(28, 204, 1, tr("个人最佳"));
  for (int i = 0; i < 4; ++i) text_ahead(28.0f * BEST_SCALE * 0.5f, 1, trc(BEST_LABELS[i]));
}

// SongBestScoreView: Oni and Ura in turn, a second each, else the hardest lower course with a record.
static void draw_best_score(const OtpvGame* g) {
  if (g->best_song < 0 || g->seats[0].option_open) return;
  const OtpvSongEntry* s = &g->songs[g->best_song];
  const OtpvCourseInfo* listed[2];
  int n = 0;
  for (int id = 3; id <= 4; ++id) {
    const int i = course_index(s, id);
    if (i >= 0 && s->courses[i].best_score > 0) listed[n++] = &s->courses[i];
  }
  for (int id = 2; id >= 0 && !n; --id) {
    const int i = course_index(s, id);
    if (i >= 0 && s->courses[i].best_score > 0) listed[n++] = &s->courses[i];
  }
  if (!n) return;
  const OtpvCourseInfo* c = listed[(int)((g->sel_ms - g->best_since) / 1000.0) % n];
  const float x = 24.0f, y = 585.0f;
  sel_nineslice("game/judge_counter/panel.png", x, y, 310, 300, 24, 64, 64, WHITE);
  cel_uv("game/lane/lane_difficulty.png", 0, (float)c->course_id * 96.0f, 132, 96, x + 10, y + 12, 64, 48, WHITE);
  sel_nineslice("game/judge_counter/bar.png", x + 76, y + 18, 216, 34, 17, 68, 34, WHITE);
  sel_text_fit(x + 184, y + 35, 28, 204, WHITE, 1, tr("个人最佳"));
  score_digits(c->best_score, x + 288, y + 81, 42, 0, WHITE);
  if (!c->has_counts) return;  // a record from before the counts were kept
  const float k = BEST_SCALE;
  for (int i = 0; i < 4; ++i) {
    const float cy = y + 106.0f + k * (35.0f + 45.0f * (float)i);
    sel_nineslice("game/judge_counter/bar.png", x + k * 26.0f, cy - k * 17.0f, k * 174.0f, k * 34.0f, k * 17.0f, k * 68.0f, k * 34.0f, WHITE);
    sel_text_c(x + k * 113.0f, cy, 28.0f * k, WHITE, 1, trc(BEST_LABELS[i]));
    score_digits(c->best_counts[i], x + k * 300.0f, cy, 38.0f * k, 0, WHITE);
  }
}

// UraSwitchButton
static void draw_ura_button(int shows_ura, float alpha) {
  const float x = 1265.0f, y = 771.0f;
  gfx_round_rect(DSX(x), DSY(y + 5), DSW(250), DSH(64), DSH(32), with_alpha(OTPV_RGBA(0, 0, 0, 89), alpha));
  gfx_round_rect(DSX(x), DSY(y), DSW(250), DSH(64), DSH(32), with_alpha(OTPV_RGB(0x1e, 0x16, 0x1a), alpha));
  gfx_round_rect(DSX(x + 5), DSY(y + 5), DSW(240), DSH(54), DSH(27),
                 with_alpha(shows_ura ? OTPV_RGB(0xe4, 0x2c, 0x8f) : OTPV_RGB(0x6c, 0x4a, 0xdc), alpha));
  sel_text_fit(1390, 803, 29, 211.6f, white_a(alpha), 1, tr(URA_NAMES[!!shows_ura]));
}

static void draw_course_panel(const OtpvGame* g) {
  const OtpvSeat* const seat = &g->seats[0];
  const float fade = course_fade(g);
  if (fade <= 0) return;
  const OtpvSongEntry* s = &g->songs[g->sel_song];
  const uint32_t tint = white_a(fade);
  const int focus = seat->diff_focus, column = focus > 3 ? 3 : focus;
  char path[80];
  if (focus >= 0) {
    snprintf(path, sizeof path, "song_select/diff_select/diff_tower_shadow/%d.png", focus);
    sel_tex(path, -140, 68, 680, 680, tint);
  }
  snprintf(path, sizeof path, "song_select/diff_select/difficulty_back/%d.png", wheel_focus(&g->wheel)->genre);
  sel_tex(path, 324, 48, 1272, 784, tint);
  const int turning = g->diff_ura_at >= 0 && g->diff_ura_frame >= 0;
  const int shows_ura = g->diff_ura_at >= 0 && g->sel_ms - g->diff_ura_at < URA_SWAP_MS ? !seat->diff_ura : seat->diff_ura;
  const float x = column >= 0 ? 745.0f + 215.0f * (float)column : column == -1 ? 572.0f : 440.0f;
  const int hidden = column == 3 && turning;
  if (column < 0) sel_tex("song_select/yellow_box/s_crown_clear.png", x - 84, 378, 168, 168, tint);
  sel_tex("song_select/diff_select/back_ja.png", 376, 398, 128, 128, tint);
  sel_tex("song_select/diff_select/option_ja.png", 508, 398, 128, 128, tint);
  if (g->seats[0].auto_play) sel_tex("song_select/modifier/mod_auto.png", 596, 486, 40, 40, tint);
  if (column >= 0 && !hidden) sel_tex("song_select/diff_select/difficulty_select_bar.png", x - 124, 379, 248, 408, tint);
  for (int i = 0; i < 4; ++i)
    draw_course_card(s, i == 3 && shows_ura ? 4 : i, 745.0f + 215.0f * (float)i, i == 3 && turning, fade);
  if (turning) draw_cell(ura_flip(seat->diff_ura), g->diff_ura_frame, 1220, 373, fade);
  sel_text_fit(960, 178, 48, 1000, tint, 1, s->title);
  sel_text_fit(960, 242, 30, 1000, tint, 1, visible_subtitle(s->subtitle));
  if (!hidden) sel_tex("song_select/diff_select/1p_balloon.png", x - 62, 308, 124, 124, tint);
  if (has_ura_switch(g) && !seat->option_open) draw_ura_button(seat->diff_ura, fade);
}

// SongSearchView.RefreshSummary: only while a search is on.
static void draw_search_summary(const OtpvGame* g) {
  char found[SEARCH_KEYWORD_BYTES + 60];
  if (!g->searching) return;
  const size_t n = (size_t)snprintf(found, sizeof found, tr("搜索结果：%d"), g->found_count);
  if (g->query.keyword[0]) snprintf(found + n, sizeof found - n, "  ·  %s", g->query.keyword);
  const int two = g->search_status[0] != 0;
  sel_text_fit(1650, two ? 413 : 430, 28, 440, WHITE, 1, found);
  if (two) sel_text_fit(1650, 447, 28, 440, WHITE, 1, g->search_status);
}

static void render_select(const OtpvGame* g) {
  const OtpvSeat* const seat = &g->seats[0];
  if (!g->song_count && !in_room(g)) return;
  const Wheel* w = &g->wheel;
  draw_select_background(g);
  text_moving(wheel_scrolling(w, g->sel_ms) || wheel_swiping(w));
  for (int pass = 0; pass < 2; ++pass) {
    for (int k = 0; k < w->near_count; ++k) {
      const int i = w->near_rows[k];
      const WheelBoard* b = &w->boards[i];
      if (b->y <= -400 || b->y >= 1480 || b->alpha <= 0.002) continue;
      if (i == w->focused && g->select_phase != 1) continue;  // the course panel stands for it
      if (pass) draw_board_balloon(g, b);
      else if (b->kind == WHEEL_SONG) draw_song_board(g, b);
      else draw_folder_board(g, b);
    }
  }
  text_moving(0);
  draw_jacket(g);
  player_tag(g, 14, 908, 1);
  don3d_draw();
  if (g->select_phase != 1) draw_course_panel(g);
  draw_score_table(g);
  draw_best_score(g);
  if (g->seats[0].auto_play && g->select_phase == 1) dtex_r("song_select/modifier/mod_auto.png", 384, 936, 40, 40);
  if (g->practice_mode)  // SongSelectView.ShowPlayMode
    text_draw_spaced(DSX(960), DSY(48), 20, 1, WHITE, 1, tr("练习模式"));
  if (g->select_phase == 1 && !g->search.open) draw_search_summary(g);
  {
    // Where upstream has ControlGuide, and CourseGuideView once the course panel takes the buttons.
    Hint hints[HINTS_MAX];
    const int browsing = g->select_phase == 1;
#ifdef OTPV_ROOMS
    if (g->room_select.on) hints_bar(hints, room_select_hints(g, hints), 1, 1);
    else if (g->remote.pick) hints_bar(hints, remote_select_hints(g, hints), 1, 1);
    else
#endif
    hints_bar(hints, browsing ? hints_wheel(g, hints) : hints_courses(g, hints), 1, browsing ? 1.0f : course_fade(g));
  }
  if (seat->option_open) draw_option_panel(g, seat);
  draw_fps(g);
  if (g->search.open && gfx_glass_ready()) search_panel_draw(&g->search);
#ifdef OTPV_ROOMS
  room_select_draw(g);
#endif
}

// ---------------------------------------------------------------- Entry (EntryViews.cs)
static void draw_entry_background(double ms) {
  // Upstream has the first at (1366, 38) and the third at (386, 72) and lets them grow to 1.5: the edge of the screen
  // cuts them. Here they are in the sky beside the tower, no larger than the other two, and whole.
  static const struct { float x, y, size; const OtpvLumen *sx, *a; } TWINKLES[4] = {
      {1280, 156, 240, &otpv_tw0_sx, &otpv_tw0_a}, {756, 196, 360, &otpv_tw1_sx, &otpv_tw1_a},
      {560, 156, 240, &otpv_tw2_sx, &otpv_tw2_a},  {1108, 284, 360, &otpv_tw3_sx, &otpv_tw3_a}};
  static const char* const STARS[4] = {
      "entry/background/twinkle/0.png", "entry/background/twinkle/0.png",
      "entry/background/twinkle/1.png", "entry/background/twinkle/1.png"};
  const double frames = ms * 0.06;
  const float f = (float)fmod(frames, 360.0);
  dtex_r("entry/background/bg.png", 0, 0, 1920, 1080);
  const uint32_t glow = white_a(lumen_sample(&otpv_lantern_a, f, 1));
  sel_tex("entry/background/glow/0.png", 0, 186, 589, 328, glow);
  sel_tex("entry/background/glow/1.png", 1331, 234, 589, 328, glow);
  if (frames < 19.0)  // the lights come on once
    sel_tex("entry/background/street_lit.png", 0, 0, 1920, 1080, white_a(lumen_sample(&otpv_street_a, (float)frames, 0)));
  // Last, where upstream has them under the glows: those are opaque pieces of the street, and cut off what of a
  // firework is within them.
  for (int i = 0; i < 4; ++i) {
    const float a = f < TWINKLES[i].a->first || f > TWINKLES[i].a->last ? 0 : lumen_sample(TWINKLES[i].a, f, 0);
    if (a <= 0.002f) continue;
    const float side = TWINKLES[i].size * lumen_sample(TWINKLES[i].sx, f, 1);
    sel_tex(STARS[i], TWINKLES[i].x - side * 0.5f, TWINKLES[i].y - side * 0.5f, side, side, white_a(a));
  }
}

// EntryCredit.Draw: 1P's row, the message blinking on credit_row `frame`, and its white flash.

static void draw_entry_credit(float alpha, float frame, float flash) {
  if (alpha <= 0.002f) return;
  const float message = lumen_sample(&otpv_credit_text_a, frame, 1);
  // 2P's row is not there: the Vita is one player's.
  const float y = 504.0f;
  const char *label = tr("单人游玩"), *start = tr("开始游戏！");
  sel_tex("entry/side_select/credit_pill.png", 380, y - 100, 1160, 200, white_a(alpha));
  const float w = sel_text_width(56, label);
  sel_text_c(517 + w * 0.5f, y, 56, with_alpha(OTPV_RGB(0, 0, 0), alpha), 0, label);
  hint_text(HINT_CIRCLE_LARGE, 1150, y, 56, white_a(alpha * message), 1, start);
  // credit_row's text_message_instance_2, lit from frame 65 to 94: the same message over itself.
  if (frame >= 65.0f && frame < 95.0f) hint_text(HINT_CIRCLE_LARGE, 1150, y, 56, white_a(alpha * message), 1, start);
  if (flash > 0.002f) sel_tex("entry/side_select/credit_flash.png", 380, y - 100, 1160, 200, white_a(alpha * flash));
}

static float entry_board_open(float frame) {
  const float o = (lumen_sample(&otpv_mode_sy, frame, 0) - 0.1857f) / (1.0f - 0.1857f);
  return fmaxf(0.0f, fminf(1.0f, o));
}

// EntryModeList.Show, EntryModeBoard.Draw
static void entry_board_text(int board, const float at[2], float open, float info, float title) {
  static const char* const TITLES[ENTRY_BOARDS] = {N_("演奏游戏"), N_("自动演奏"), N_("段位道场"), N_("练习模式"),
                                                    N_("幽灵对战"),
#ifdef OTPV_ROOMS
                                                    N_("联机演奏"),
#endif
                                                    N_("远程双人"), N_("世界"), N_("游戏设置")};
  static const char* const INFO[ENTRY_BOARDS][3] = {{N_("自由选择喜欢的歌曲"), N_("和难度来游玩！")},
                                                    {N_("由 AUTO 示范演奏，"), N_("成绩不会记录！")},
                                                    {N_("连续演奏三首歌曲，"), N_("努力达成所有课题！"), N_("合格即可获得段位认定！")},
                                                    {N_("选择小节和速度，"), N_("可以反复练习！")},
                                                    {N_("和其他玩家的演奏记录"), N_("在同一谱面上对决吧！")},
#ifdef OTPV_ROOMS
                                                    {N_("在线上房间里"), N_("和大家一起演奏吧！")},
#endif
                                                    {N_("和远方的朋友"), N_("一起演奏同一首歌吧！")},
                                                    {N_("走进街机厅"), N_("和大家一起打太鼓！")},
                                                    {N_("在这里可以更改"), N_("游戏的设置！")}};
  const float cx = 960.0f + at[0];
  if (info > 0.001f) {
    const int lines = INFO[board][2] ? 3 : 2;
    for (int k = 0; k < lines; ++k) sel_text_c(cx, 594.5f + 53 * ((float)k - (float)(lines - 1) * 0.5f) + at[1], 34, white_a(info), 1, tr(INFO[board][k]));
  }
  sel_text_c(cx, 539 - 101 * open + at[1], 72, white_a(title), 1, tr(TITLES[board]));
}

static void draw_entry_boards(const OtpvGame* g) {
  static const char* const PICTURES[ENTRY_BOARDS][2] = {  // closed, open (Entry.unity)
      {"entry/mode_select/box/1.png", "entry/mode_select/box/0.png"},
      {"entry/mode_select/box/1.png", "entry/mode_select/box/0.png"},
      {"entry/mode_select/box/7.png", "entry/mode_select/box/6.png"},
      {"entry/mode_select/box/3.png", "entry/mode_select/box/2.png"},
      {"ghost/ghost_board_closed.png", "ghost/ghost_board_open.png"},
#ifdef OTPV_ROOMS
      {"multi/entry_board_closed.png", "multi/entry_board_open.png"},
#endif
      {"entry/mode_select/remote_board_closed.png", "entry/mode_select/remote_board_open.png"},
      {"entry/mode_select/world_board_closed.png", "entry/mode_select/world_board_open.png"},
      {"entry/mode_select/box/10.png", "entry/mode_select/box/9.png"}};
  if (g->entry_shown_at < 0) return;
  const float in = (float)((g->entry_ms - g->entry_shown_at) * 0.06);
  const int entering = in <= OTPV_MODE_CHOOSE - OTPV_MODE_IN - 1.0f;
  const double chosen = g->entry_selected_at < 0 ? -1 : g->entry_ms - g->entry_selected_at;
  const float fade = chosen < 0 ? 1.0f : (float)fmax(0, 1 - chosen / ENTRY_FADE_MS);
  const float pulse = lumen_sample(&otpv_glow_a, (float)fmod(g->entry_ms * 0.06, 60.0), 1);
  if (fade <= 0.001f) return;
  for (int i = 0; i < g->entry_board_count; ++i) {
    const int selected = i == g->entry_focus, board = g->entry_boards[i];
    float at[2], alpha = fade, open, info, cursor;
    entry_board_at(g, i, at);
    const int moving = entering || g->entry_ms - g->entry_board[i].open_at < 420;
    if (entering) {
      const float f = OTPV_MODE_IN + in;
      open = selected ? entry_board_open(f) : 0;
      info = selected ? lumen_sample(&otpv_mode_info_a, f, 0) : 0;
      cursor = selected ? lumen_sample(&otpv_mode_cursor_a, f, 0) : 0;
      alpha *= lumen_sample(&otpv_mode_a, f, 0);
      if (!selected) {  // it flies in from three slots out (mode_list's `in`: 170, 878)
        const float sign = i < g->entry_focus ? -1.0f : 1.0f;
        const float t = fmaxf(0.0f, fminf(1.0f, (in - 10.0f) / 12.0f));
        const float left = (1.0f - t) * (1.0f - t);
        float slot[2];
        entry_slot(i - g->entry_focus, slot);
        at[0] += left * (sign * 170.0f - slot[0]);
        at[1] += left * (sign * 878.0f - slot[1]);
      }
    } else {
      const float u = (float)fmax(0, (g->entry_ms - g->entry_board[i].open_at) * 0.06);
      const float f = g->entry_board[i].opening ? OTPV_MODE_ON + fminf(u, OTPV_MODE_OFF - OTPV_MODE_ON - 1.0f)
                                                : OTPV_MODE_OFF + fminf(u, OTPV_MODE_IN - OTPV_MODE_OFF - 1.0f);
      cursor = open = entry_board_open(f);
      info = lumen_sample(&otpv_mode_info_a, f, 0);
    }
    if (alpha <= 0.001f) continue;
    const float x = 380.0f + at[0], y = 305.0f + at[1];
    if (cursor > 0.002f)
      sel_tex("entry/mode_select/box_highlight_center.png", x, y, 1160, 460, white_a(alpha * cursor * pulse));
    if (open < 0.999f) sel_tex(PICTURES[board][0], x, y, 1160, 460, white_a(alpha * (1 - open)));
    if (open > 0.001f) sel_tex(PICTURES[board][1], x, y, 1160, 460, white_a(alpha * open));
    text_moving(moving);
    entry_board_text(board, at, open, alpha * info, entering && selected ? alpha * info : alpha);
    text_moving(0);
    const float c = (float)(chosen * 0.06);
    if (selected && chosen >= 0 && c <= 34.0f) {
      const float flash = lumen_sample(&otpv_mode_flash_a, OTPV_MODE_CHOOSE + c, 0);
      if (flash > 0.002f) sel_tex("entry/mode_select/box/8.png", x, y, 1160, 460, white_a(flash));
    }
  }
}

static void render_entry(const OtpvGame* g) {
  const double joined = g->entry_joined ? g->entry_ms - g->entry_joined_at : -1;
  draw_entry_background(g->entry_ms);
  draw_entry_boards(g);
  {
    const int stars = online_stars(), part = g->pointer.down ? g->pointer.about : ABOUT_NONE;
    about_draw(stars, part && (int)about_at(g->pointer.x, g->pointer.y, stars) == part ? (AboutPart)part : ABOUT_NONE);
  }
  // EntryScene.ShowExpiredAccounts: 8 s, the last half of one fading out.
  const float notice = g->expired_at < 0 ? 0 : (float)fmin(1, (8000 - (g->entry_ms - g->expired_at)) / 500);
  if (notice > 0) {
    gfx_rect(DSX(210), DSY(108), DSW(1500), DSH(84), with_alpha(OTPV_RGBA(0, 0, 0, 184), notice));
    sel_text_fit(960, 150, 40, 1460, white_a(notice), 1, tr("1P 的 OurTaiko 登录已过期，请在加入时重新登录。"));
  }
  if (!g->entry_joined) {
    draw_entry_credit(lumen_sample(&otpv_credit_fade_a, (float)fmin(15, 5 + g->entry_ms * 0.06), 1),
                      5.0f + (float)fmod(g->entry_ms * 0.06, 120.0), 0);
  } else {
    const float t = (float)(joined * 0.06);
    draw_entry_credit(lumen_sample(&otpv_credit_fade_a, fminf(16 + fmaxf(0, t - 25), 35), 0), 5.0f,
                      lumen_sample(&otpv_credit_flash_a, OTPV_CREDIT_CHOOSE + fminf(t, 24), 0));
  }
  const float plate = joined < 0 ? 0.0f : (float)fmin(1, joined / 200.0);
  {
    // Where upstream has ControlGuide; it comes with the list. Before that the credit row says what to press.
    const double shown = fmin(1, (g->entry_ms - g->entry_shown_at) / 200);
    const double gone = g->entry_selected_at < 0 ? 0 : (g->entry_ms - g->entry_selected_at) / ENTRY_FADE_MS;
    Hint hints[HINTS_MAX];
    if (joined >= 0) hints_bar(hints, hints_entry(g, hints), plate, (float)(shown - gone));
  }
  // Entry.unity Nameplate (14,910) 408x96; EntryDons stands the Don above everything on the Stage.
  player_tag(g, 14, 910, plate);
  if (g->entry_joined) don3d_draw();
  draw_fps(g);
  if (g->login.open && gfx_glass_ready()) login_draw(&g->login);
  friends_draw();
  if (g->overlay.visible) settings_overlay_draw(&g->overlay, &g->settings);
  if (g->page_card.visible) page_card_draw(&g->page_card);
}

// ---------------------------------------------------------------- Play
// SongClock's time: upstream's loops start at the music, the chart here at its first measure.
static double chart_song_ms(const OtpvGame* g, const OtpvSeat* seat) { return g->song_ms - seat->chart.offset_ms; }

// PlayScene.RotateSubtitle: the subtitle and the maker by turns, 4 s each, through pauses too.
static const char* play_subtitle(const OtpvGame* g, const OtpvSongEntry* s) {
  const char* sub = visible_subtitle(s->subtitle);
  const int has_sub = sub && sub[strspn(sub, " \t")] != 0, has_maker = s->maker[strspn(s->maker, " \t")] != 0;
  if (!has_maker) return has_sub ? sub : "";
  if (!has_sub) return s->maker;
  return (int)(g->real_ms / 4000.0) % 2 ? s->maker : sub;
}

// JudgeCounterView.PlaceGlyph: a glyph `height` tall whose ink ends at `right`, on the baseline of a cell
// `full` tall about cy. Returns where the next one's ink ends.
static float rate_glyph(const char* rel, int cell, float cell_w, float right, float ink_left, float ink_right,
                        float height, float full, float cy) {
  const float scale = height / 64.0f, w = cell_w * scale;
  const float down = (full - height) * (53.0f / 64.0f - 0.5f);
  dtex_uv(rel, (float)cell * cell_w, 0, cell_w, 64, right + (cell_w - ink_right) * scale - w,
          cy + down - height * 0.5f, w, height, WHITE);
  return right - (ink_right - ink_left - 4.0f) * scale;
}

// JudgeCounterView: a rate in tenths of a percent, all but its whole part smaller.
static void draw_rate(int tenths, float right, float cy, float full) {
  const char* nums = "game/lane/score_number.png";
  const float small = full * 0.78f;
  right = rate_glyph("game/judge_counter/rate_percent.png", 0, 46, right, 0, 46, small, full, cy);
  right = rate_glyph(nums, tenths % 10, 56, right, 11, 45, small, full, cy);
  right = rate_glyph("game/judge_counter/rate_dot.png", 0, 22, right, 0, 22, small, full, cy);
  for (int whole = tenths / 10, first = 1; first || whole > 0; whole /= 10, first = 0)
    right = rate_glyph(nums, whole % 10, 56, right, 11, 45, full, full, cy);
}

// Where what belongs to a lane is, by PlayerLane.Place, in design px of the screen: the one of Play.Single.unity, which
// Play.Double.unity has above, and the one below it. The lower one's gauge hangs under it and is partly the upper's
// turned over (a scale of -1), partly pictures of its own.
typedef struct {
  float top;
  int flipped;
  const char *cover, *gauge_empty, *gauge_bar, *gauge_bar_fade, *announce_bg, *announce_digit;
  float difficulty, score_cover, score, additions, timing, rank, balloon, drumroll, announce, counter_x, counter_y, plate;
  float empty, bar, cap, gold_top, gold_bottom, rainbow, fade, gold_fade, tick, clear, soul, fire;  // SoulGauge.prefab
  double arc_a[2], arc_b[2]; float arc_to, burst;  // NoteArcPath, GaugeHitEffectLayout: from the lane's own top
} LanePlace;
static const LanePlace LANES[2] = {
    {276, 0, LANE_COVER, "game/gauge/1p_unfilled.png", "game/gauge/1p_bar.png", "game/gauge/1p_bar_fade.png",
     "game/combo/announce_bg_1p.png", "game/combo/announce_digit_1p.png",
     346, 288, 281.5f, 276, 240, 158, 195, 5, 12, 396, 12, 437,
     204, 249, 213, 216, 250, 209, 249, 216, 216, 202, 202, 83,
     {196.8, -474.8}, {-300.4, -419.3}, -30, -30},
    {540, 1, "game/lane/2p_lane_cover.png", "game/gauge/2p_unfilled.png", "game/gauge/2p_bar.png", "game/gauge/2p_bar_fade.png",
     "game/combo/announce_bg_2p.png", "game/combo/announce_digit_2p.png",
     638, 747, 740.5f, 846, 840, 922, 639, 833, 840, 388, 868, 547,
     792, 798, 795, 830, 798, 793, 798, 798, 792, 814, 790, 671,
     {178.5, 486.4}, {-314.9, 414.3}, 294, 300}};

// A picture of a sheet, upside down on the lower lane.
static void placed_cel(const char* rel, const LanePlace* at, float sx, float sy, float sw, float sh, float x, float y, float w, float h, uint32_t tint) {
  const float ex = 0.5f * w / sw, ey = 0.5f * h / sh;  // as cel_uv
  dtex_uv(rel, sx + 0.5f, at->flipped ? sy + sh - 0.5f : sy + 0.5f, sw - 1.0f, at->flipped ? 1.0f - sh : sh - 1.0f, x + ex, y + ey,
          w - 2.0f * ex, h - 2.0f * ey, tint);
}
static void placed_uv(const char* rel, const LanePlace* at, float sx, float sy, float sw, float sh, float x, float y, float w, float h, uint32_t tint) {
  dtex_uv(rel, sx, at->flipped ? sy + sh : sy, sw, at->flipped ? -sh : sh, x, y, w, h, tint);
}
static void placed_tex(const char* rel, const LanePlace* at, float x, float y, float w, float h) {
  const GfxTexture* const t = skin_get(rel);
  if (t) placed_uv(rel, at, 0, 0, (float)gfx_texture_width(t), (float)gfx_texture_height(t), x, y, w, h, WHITE);
}

// JudgeCounter (LaneHud): 200x178 at scale .9 from (396,12) of the screen; the rows' own units below.
static void draw_judge_counter(const OtpvSeat* seat, const LanePlace* at) {
  const float k = 0.9f, x0 = at->counter_x, y0 = at->counter_y;
  // max_combo_ja's words, with their places from the sheet's top.
  static const struct { float sx, sy, sw, sh, cy, bar, w, h; } row[4] = {
      {13, 1, 42, 49, 55, 100, 25.2f, 29.4f}, {13, 66, 43, 47, 89, 100, 25.8f, 28.2f},
      {12, 129, 76, 47, 123, 100, 45.6f, 28.2f}, {8, 190, 123, 47, 157, 100, 73.8f, 28.2f}};
  const int count[4] = {seat->good, seat->ok, seat->bad, seat->rolls};
  sel_nineslice("game/judge_counter/panel.png", x0, y0, 200 * k, 178 * k, 24 * k, 64, 64, WHITE);
#define BAR(cx, cy, w) sel_nineslice("game/judge_counter/bar.png", x0 + ((cx) - (w) * 0.5f) * k, \
                                     y0 + ((cy) - 15.0f) * k, (w) * k, 30 * k, 15 * k, 68, 34, WHITE)
  BAR(40.0f, 21.0f, 68.0f);
  {
    const float px = 26.0f * k * 0.5f;
    const char rate[] = "良率";  // lang: keep, the panel is Japanese art
    text_draw_in(GFX_FONT_TITLE, DSX(x0 + 40 * k) - text_width_in(GFX_FONT_TITLE, px, rate) * 0.5f, DSY(y0 + 21 * k),
                 px, WHITE, 1, rate);
  }
  for (int i = 0; i < 4; ++i) {
    BAR(56.0f, row[i].cy, row[i].bar);
    dtex_uv("result/score/max_combo_ja.png", row[i].sx, row[i].sy, row[i].sw, row[i].sh,
            x0 + (56 - row[i].w * 0.5f) * k, y0 + (row[i].cy - row[i].h * 0.5f) * k, row[i].w * k, row[i].h * k, WHITE);
    score_digits(count[i], x0 + 192 * k, y0 + row[i].cy * k, 32 * k, 0, WHITE);
  }
#undef BAR
  const long total = (long)seat->good + seat->ok + seat->bad;
  draw_rate(total ? (int)((seat->good * 2L + seat->ok) * 500 / total) : 1000, x0 + 192 * k, y0 + 21 * k, 36 * k);
}

// Play.Practice: the panel of judgments, the band under the lane with the speed and the measure, and how
// far the play is and has been.
static void draw_practice_hud(const OtpvGame* g) {
  const OtpvSeat* const seat = &g->seats[0];
  static const struct { float y, bar, sx, sy, sw, sh, w, h; } row[4] = {
      {130, 130, 13, 1, 42, 49, 50.4f, 58.8f}, {208, 130, 13, 66, 43, 47, 51.6f, 56.4f},
      {286, 130, 12, 129, 76, 47, 91.2f, 56.4f}, {390, 130, 8, 190, 123, 47, 147.6f, 56.4f}};
  const int count[4] = {seat->good, seat->ok, seat->bad, seat->rolls};
  const long total = (long)seat->good + seat->ok + seat->bad;
  const float top = 588;
  sel_nineslice("game/judge_counter/panel.png", 0, top, 489, 492, 24, 64, 64, WHITE);
  sel_nineslice("game/judge_counter/bar.png", 25, top + 36, 150, 60, 17, 68, 34, WHITE);
  const char rate[] = "良率";  // lang: keep, the panel is Japanese art
  text_draw_in(GFX_FONT_TITLE, DSX(100) - text_width_in(GFX_FONT_TITLE, 26, rate) * 0.5f, DSY(top + 66), 26, WHITE, 1, rate);
  draw_rate(total ? (int)((seat->good * 2L + seat->ok) * 500 / total) : 1000, 465, top + 66, 72);
  for (int i = 0; i < 4; ++i) {
    const float cy = top + row[i].y + 30;
    sel_nineslice("game/judge_counter/bar.png", 80 - row[i].bar * 0.5f, cy - 30, row[i].bar, 60, 17, 68, 34, WHITE);
    dtex_uv("result/score/max_combo_ja.png", row[i].sx, row[i].sy, row[i].sw, row[i].sh, 80 - row[i].w * 0.5f,
            cy - row[i].h * 0.5f, row[i].w, row[i].h, WHITE);
    score_digits(count[i], 290, cy, 76, 0, WHITE);
    if (i < 3) draw_rate(total ? (int)(count[i] * 1000L / total) : 0, 465, cy, 52);
  }

  const PracticeProgress* at = &g->practice.at;
  char text[2][32];
  snprintf(text[0], sizeof text[0], "%d.%d×", at->speed / 10, at->speed % 10);
  snprintf(text[1], sizeof text[1], "%d / %d", (g->paused ? at->measure : practice_measure_of(at, g->song_ms)) + 1, at->count);
  const char* const words[4] = {"曲テンポ", text[0], "小節", text[1]};  // lang: keep, Play.Practice.unity has no other
  float x = 14;
  for (int i = 0; i < 4; ++i) {  // HorizontalLayoutGroup
    text_draw_in(GFX_FONT_TITLE, DSX(x), DSY(564), 16, WHITE, 1, words[i]);
    x += text_width_in(GFX_FONT_TITLE, 16, words[i]) * 2 + 12 + (i == 1 ? 40 : 0);
  }

  const float left = 501, bar = 551, w = 1335, h = 27;
  const float now = (float)practice_fraction(at, g->song_ms, seat->chart.duration_ms);
  gfx_rect(DSX(left), DSY(bar), DSW(w), DSH(h), OTPV_RGB(101, 102, 101));
  if (g->practice.furthest > 0)
    gfx_rect(DSX(left), DSY(bar), DSW(w * (float)g->practice.furthest), DSH(h), OTPV_RGB(205, 204, 205));
  if (now > 0) {  // VerticalGradientGraphic, a row at a time
    static const float red[5][2] = {{0, .937f}, {.1389f, 1}, {.1944f, 1}, {.6389f, .937f}, {.9167f, .537f}};
    static const float green[5][2] = {{0, 0}, {.1389f, .4745f}, {.1944f, .4745f}, {.6389f, .0157f}, {.9167f, 0}};
    static const float blue[4][2] = {{0, 0}, {.1389f, .451f}, {.1944f, .451f}, {.6389f, 0}};
    const float y0 = DSY(bar), y1 = DSY(bar + h);
    for (float y = y0; y < y1; y = floorf(y) + 1) {
      const float to = fminf(y1, floorf(y) + 1), t = ((y + to) * 0.5f - y0) / (y1 - y0);
      gfx_rect(DSX(left), y, DSW(w * now), to - y,
               OTPV_RGB((uint32_t)(anim_curve(red, 5, t) * 255 + 0.5f), (uint32_t)(anim_curve(green, 5, t) * 255 + 0.5f),
                        (uint32_t)(anim_curve(blue, 4, t) * 255 + 0.5f)));
    }
  }
  for (int i = 0; i < seat->chart.gogo_count; ++i) {
    const OtpvGogo* s = &seat->chart.gogos[i];
    if (!s->on || (s->branch >= 0 && s->route != g->practice.route)) continue;
    sel_tex("game/practice/gogo_marker.png",
            left + w * (float)practice_fraction(at, s->time_ms, seat->chart.duration_ms) - 42 * 0.49583334f,
            bar + 27 - 49 * (1 - 0.87142855f), 42, 49, WHITE);
  }
}

static void draw_soul(const OtpvGame* g, const OtpvSeat* seat, const LanePlace* at, int clear) {
  // SoulGaugeView.ShowSoul: from the full gauge on, whether or not its last cell is in yet. The fire is
  // 320x320 at .75 about (1877,-73) (SoulGauge.prefab), a frame every 50 ms of the song.
  const int full = seat->gauge >= 10000.0;
  const int flame = (int)(fmax(0, chart_song_ms(g, seat)) / 50) % 8;
  if (full) {
    char fire[64];
    snprintf(fire, sizeof fire, "game/gauge/tamashii_fire/%d.png", flame);
    trimmed_cel(fire, 0, 0, 1757, at->fire, 240, 240, WHITE);
  }
  dtex_r(clear ? "game/gauge/tamashii.png" : "game/gauge/tamashii_dark.png", 1790.0f,
         at->soul, 88.0f, 88.0f);
  // Alpha(soulOverlay, 0.5f), an Image without a material; on over frames 0, 1, 4 and 5.
  if (full && flame % 4 < 2)
    sel_tex("game/gauge/tamashii_overlay.png", 1790, at->soul, 88, 88, OTPV_RGBA(255, 255, 255, 128));
}

// SoulGauge.prefab as SoulGaugeView.Dan has it: all of it one bar, gold once it is where the course wants it.
static void draw_dan_gauge(const OtpvGame* g, const OtpvSeat* seat, const LanePlace* at);
static void draw_soul_gauge(const OtpvGame* g, const OtpvSeat* seat, const LanePlace* at) {
  if (g->dan_mode) {
    draw_dan_gauge(g, seat, at);
    return;
  }
  const int clear_cell = clear_cells(g, seat);
  const float shift = (float)(clear_cell - 30) * 21.0f;

  GfxTexture* empty = skin_get(at->gauge_empty);
  const float pieces[][3] = {
      {0.0f, 18.0f, 18.0f}, {20.0f, 24.0f, 597.0f + shift}, {26.0f, 55.0f, 29.0f},
      {57.0f, 61.0f, 418.0f - shift}, {63.0f, 65.0f, 2.0f}, {67.0f, 71.0f, 136.0f}};
  if (empty) {
    float x = 720.0f;
    const float eh = (float)gfx_texture_height(empty);
    for (int i = 0; i < 6; ++i) {
      const float from = pieces[i][0], to = pieces[i][1], w = pieces[i][2];
      gfx_texture_draw_uv(empty, from, at->flipped ? eh : 0.0f, to - from, at->flipped ? -eh : eh, DSX(x), DSY(at->empty),
                          DSW(w), DSH(eh), WHITE);
      x += w;
    }
  }

  // SoulGaugeView.ShowTime: FilledCells = floor(points*50/10000); a cell counted since
  // previousPoints is still fading in over CellFade.anim's 450 ms, so it is hidden from the
  // solid runs and the fade sprite (one bar's width, the clear cell's capFade or the gold
  // cells' goldFade) is drawn over it instead.
  const int filled = (int)(seat->gauge / 200.0);  // 0..50 cells of 2%
  const int length = filled > 50 ? 50 : filled;
  const double cell_elapsed = (g->song_ms - seat->gauge_cell_changed_ms) * 0.001;
  const int prev_filled = (int)(seat->gauge_prev_points / 200.0);
  const int pending = length > prev_filled && cell_elapsed >= 0.0 && cell_elapsed < 0.45;
  const int solid = pending ? length - 1 : length;
  for (int cell = 0; cell < solid && cell < clear_cell - 1; ++cell) {
    dtex_r(at->gauge_bar, 738.0f + (float)cell * 21.0f, at->bar, 21.0f, 33.0f);
  }
  if (seat->gauge >= clear_cell * 200 && !(pending && length == clear_cell)) {
    placed_tex("game/gauge/bar_clear_transition.png", at, 738.0f + (float)(clear_cell - 1) * 21.0f,
               at->cap, 24.0f, 72.0f);
  }
  for (int cell = clear_cell; cell < solid; ++cell) {
    const float cx = 738.0f + (float)cell * 21.0f;
    placed_tex("game/gauge/bar_clear_top.png", at, cx, at->gold_top, 21.0f, 34.0f);
    dtex_r("game/gauge/bar_clear_bottom.png", cx, at->gold_bottom, 21.0f, 32.0f);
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
    float rt = seat->full_gauge_sec;
    if (rt >= 1.2f) rt = 0.6f + fmodf(rt - 0.6f, 0.6f);
    const int k = (int)(rt / 0.075f);
    const float u = rt / 0.075f - (float)k;
    const int celA = k % 8, celB = (k + 1) % 8;
    const float aA = fminf(1.0f, fmaxf(0.0f, rt / 0.45f));
    float aB;
    if (rt >= 0.45f) aB = u;
    else aB = (u * u + (float)k * u) / 6.0f;  // keys: window k ramps to (k+1)/6
    if (celA < 8) placed_cel(rainbow, at, 0.0f, 78.0f * (float)celA, 1057.0f, 78.0f, 731.0f, at->rainbow,
                             1057.0f, 78.0f, OTPV_RGBA(255, 255, 255, (uint32_t)(aA * 255.0f)));
    if (celB < 8) placed_cel(rainbow, at, 0.0f, 78.0f * (float)celB, 1057.0f, 78.0f, 731.0f, at->rainbow,
                             1057.0f, 78.0f, OTPV_RGBA(255, 255, 255, (uint32_t)(aB * 255.0f)));
  }
  // SoulGauge.prefab: the cell that fades in is over the rainbow and under the grid.
  if (pending) {
    const char* fs = length == clear_cell ? "game/gauge/bar_clear_transition_fade.png"
                   : length > clear_cell ? "game/gauge/bar_clear_fade.png"
                                         : at->gauge_bar_fade;
    GfxTexture* ft = skin_get(fs);
    if (ft) {
      const float fa = (float)(cell_elapsed / 0.45);
      sel_tex(fs, 738.0f + (float)(length - 1) * 21.0f,
              length >= clear_cell ? at->gold_fade : at->fade,
              (float)gfx_texture_width(ft), (float)gfx_texture_height(ft),
              OTPV_RGBA(255, 255, 255, (uint32_t)(fa * 255.0f)));
    }
  }
  GfxTexture* tick = skin_get("game/gauge/tick.png");
  if (tick) {
    for (int cell = 0; cell <= 50; ++cell) {
      const float cut = (cell >= clear_cell) ? 0.0f : 33.0f;
      const float w = (float)gfx_texture_width(tick), h = (float)gfx_texture_height(tick) - cut;
      gfx_texture_draw_uv(tick, 0.0f, at->flipped ? cut + h : cut, w, at->flipped ? -h : h, DSX(732.0f + (float)cell * 21.0f),
                          DSY(at->flipped ? at->tick : at->tick + cut), DSW(w), DSH(h), OTPV_RGBA(255, 255, 255, 173));
    }
  }

  const int clear = seat->gauge >= clear_cell*200;
  dtex_r(clear ? "game/gauge/clear_ja.png" : "game/gauge/clear_dark_ja.png", 1350.0f + shift,
         at->clear, 200.0f, 70.0f);
  draw_soul(g, seat, at, clear);
}

static void draw_dan_gauge(const OtpvGame* g, const OtpvSeat* seat, const LanePlace* at) {
  const float lane_top = at->top;
  static const float HOUSING[4][3] = {{0, 20, 20}, {20, 28, 1042}, {28, 54, 26}, {54, 62, 112}};  // columns, drawn that wide
  static const char HOUSE[] = "game/gauge_dan/border.png", RAINBOW[] = "game/gauge_dan/rainbow.png";
  const float x = 738, y = lane_top - 27, h = 33;
  int border = dan_border_cell(g);
  if (border <= 0 || border > 50) border = 50;
  const int length = (int)(seat->gauge / 200) < 50 ? (int)(seat->gauge / 200) : 50, lit = length >= border;
  const double since = (g->song_ms - seat->gauge_cell_changed_ms) * 0.001;
  const int pending = length > (int)(seat->gauge_prev_points / 200) && since >= 0 && since < 0.45;
  const int solid = pending ? length - 1 : length, width = solid * 21 < 1044 ? solid * 21 : 1044;
  for (int i = 0, at = 720; i < 4; at += (int)HOUSING[i++][2]) {
    const float in = i % 2 ? 2 : 0;  // clear of the columns beside the run
    sel_uv(HOUSE, (HOUSING[i][0] + in) / 62, 0, (HOUSING[i][1] - in) / 62, 1, (float)at, lane_top - 74, HOUSING[i][2], 88, WHITE);
  }
  gfx_rect(DSX(x), DSY(y), DSW(20.88f * (float)border), DSH(h), OTPV_RGB(105, 0, 0));
  if (width > 0) sel_tex(lit ? "game/gauge/bar_clear_top.png" : "game/gauge/1p_bar.png", x, y, (float)width, h, WHITE);
  if (length == 50) {
    float t = seat->full_gauge_sec;
    if (t >= 1.2f) t = 0.6f + fmodf(t - 0.6f, 0.6f);
    const int k = (int)(t / 0.075f);
    const float u = t / 0.075f - (float)k, next = t >= 0.45f ? u : (u * u + (float)k * u) / 6;
    for (int i = 0; i < 2; ++i) {
      const float row = (float)((k + i) % 8);
      sel_uv(RAINBOW, 0, row / 8, 1, (row + 1) / 8, 720, lane_top - 34, 1080, 48, white_a(i ? next : fminf(1, t / 0.45f)));
    }
  }
  if (pending && length > 0)
    sel_tex(lit ? "game/gauge/bar_clear_top.png" : "game/gauge/1p_bar_fade.png", x + (float)(length - 1) * 21, y, 21, h, white_a((float)(since / 0.45)));
  GfxTexture* tick = skin_get("game/gauge/tick.png");
  for (int cell = 0; cell <= 50 && tick; ++cell) {
    const float w = (float)gfx_texture_width(tick), th = (float)gfx_texture_height(tick) - 33;
    gfx_texture_draw_uv(tick, 0, 33, w, th, DSX(732 + (float)cell * 21), DSY(lane_top - 27), DSW(w), DSH(th), OTPV_RGBA(255, 255, 255, 173));
  }
  draw_soul(g, seat, at, lit);
}

// NoteLaneRenderer.RenderMoji: the text under a note, 123 design px below it. Moji0..11 occupy rows
// 1..12 of the atlas, the Kadon's Moji12 row 0; a drumroll has a strip from its head to its tail and the tail's own text.
static void draw_moji(int moji, float x, float y, float degrees, uint32_t tint) {
  if (moji < 0) return;
  turned_uv("game/notes/moji.png", 0, moji == 12 ? 0 : (moji + 1) * 48, 256, 48, x, y + 123, 256, 48, 0.5f, degrees, tint);
}

// NoteLaneRenderer.RollTurn: what lies between a drumroll's head and its tail turns toward the tail, mirrored
// when that is to the left. Returns the turn, anticlockwise.
static float roll_turn(float length, float down, float* direction, float* span) {
  *direction = length < 0.0f ? -1.0f : 1.0f;
  *span = sqrtf(length * length + down * down);
  return down == 0.0f ? 0.0f : atan2f(-*direction * down, fabsf(length)) * 57.2957795f;
}

static void note_caption(const OtpvNote* n, int moji, uint32_t tint, float x, float y, float tail_x, float tail_y) {
  const int drumroll = n->kind == OTPV_NOTE_ROLL || n->kind == OTPV_NOTE_BIG_ROLL;
  if (moji < 0) return;
  if (!drumroll) {
    if (x >= 370 && x <= 2048) draw_moji(moji, x, y, 0, tint);
    return;
  }
  if (fmaxf(x, tail_x) < -128 || fminf(x, tail_x) > 2048) return;  // LaneCull.MojiReach, from the screen's left edge
  float direction, span;
  const float turn = roll_turn(tail_x - x, tail_y - y, &direction, &span);
  const float width = span + direction * 8.0f;  // the strip's own width points rightward either way
  turned_uv("game/notes/moji_drumroll_mid.png", 0, 0, 8, 48, x, y + 123, direction * width, 48, 0, turn, WHITE);
  draw_moji(moji, x, y, 0, WHITE);
  draw_moji(10, tail_x, tail_y, turn, WHITE);
}

// NoteArcPath.Position: the thirty-frame cubic flight in lane-local design units, Y down, from the judge (618,110),
// moved by `from`, to the soul badge (1834,-30), or below the lower lane.
static void note_arc_pos(double t, const float from[2], const LanePlace* at, double* ox, double* oy) {
  if (t < 0.0) t = 0.0;
  if (t > 1.0) t = 1.0;
  const double u = 1.0 - t;
  const double a = 3.0 * u * u * t, b = 3.0 * u * t * t;
  *ox = (u*u*u + a) * (618.0 + from[0]) + a * (at->arc_a[0]) + (b + t*t*t) * 1834.0 + b * (at->arc_b[0]);
  *oy = (u*u*u + a) * (110.0 + from[1]) + a * (at->arc_a[1]) + (b + t*t*t) * at->arc_to + b * (at->arc_b[1]);
}

static const char* arc_sprite(int kind) {
  static const char* const small[] = {"Note1", "Note2", "Note3", "Note4"};
  return kind == OTPV_NOTE_KADON ? "Note16" : kind >= 1 && kind <= 4 ? small[kind - 1] : NULL;
}

static void draw_flights(const OtpvGame* g, const OtpvSeat* seat, const LanePlace* at) {
  // NoteArcView.ShowTrails: a big note's trail lives 5 + 8*3 + 13 frames (60 fps, ~0.7 s); at
  // frames 5 + 3 j (j = 0..8) it leaves a firework burst at the arc point the note reached at
  // frame 2.58 + 3.085 j, each burst cycling the thirteen 256 px frames of firework.png.
  // Each spark and each trail is put under those there already (SetAsFirstSibling).
  for (int k = 0; k < 16; ++k) {
    const int t_i = (seat->trail_next + 15 - k) % 16;
    const double start = seat->trail_start_ms[t_i];
    if (start <= -1e11) continue;
    const double frame = (g->song_ms - start) * 0.001 / 0.01667;
    if (frame < 0.0 || frame >= 5.0 + 8.0 * 3.0 + 13.0) continue;
    for (int j = 8; j >= 0; --j) {
      const double age = frame - (5.0 + 3.0 * j);
      if (age < 0.0 || age >= 13.0) continue;
      double px, py;
      note_arc_pos((2.58 + 3.085 * j) / 30.0, seat->trail_from[t_i], at, &px, &py);
      const int f = (int)age;
      dtex_uv("game/hit_effect/firework.png", (float)(f % 4) * 256.0f, (float)(f / 4) * 256.0f,
              256.0f, 256.0f, (float)px - 128.0f, at->top + (float)py - 128.0f, 256.0f, 256.0f,
              WHITE);
    }
  }
  // NoteArcView.Spawn: the flying note head along NoteArcPath.
  for (int i=0; i<FLY_COUNT(seat); ++i) {
    const OtpvFlyNote* f = &seat->fly_notes[(seat->fly_next+i)%FLY_COUNT(seat)];
    const char* sprite = arc_sprite(f->kind);
    if (!f->active || !sprite) continue;
    const double t = fminf(1.0, f->age / ARC_SECONDS);
    double fx, fy;
    note_arc_pos(t, f->from, at, &fx, &fy);
    atlas_sprite(NOTES_ATLAS,sprite,(float)fx-96,(float)(at->top+fy)-96,WHITE);
  }
  const char* landed = arc_sprite(seat->landed_kind);
  if (seat->landed_timer<=0 || !landed) return;
  float t = .383f-seat->landed_timer;
  float size = 185.6f+162.4f*fminf(1,fmaxf(0,(t-.1167f)/.266f));
  int cel = t<.0333f ? 0 : t<.0666f ? 1 : 2;
  uint32_t oa = (unsigned)(255*fminf(1,seat->landed_timer/.083f));
  // GaugeHitEffect.anim: each colour channel is stepped (Infinity tangents) at 0.1167 or 0.1547 s; an Image
  // without a material.
  uint32_t burst_tint = (t < 0.1167f) ? OTPV_RGBA(253, 249, 0, oa)
                      : (t < 0.1547f) ? OTPV_RGBA(255, 161, 0, oa)
                                      : OTPV_RGBA(230, 41, 55, oa);
  dtex_uv("game/gauge/hit_effect.png",232*cel,0,232,232,1834-size/2,at->top+at->burst-size/2,size,size,burst_tint);
  atlas_sprite(NOTES_ATLAS,landed,1738,at->top+at->burst-96,OTPV_RGBA(255,255,255,oa));
}

static float smooth01(float t) {
  t = fmaxf(0.0f, fminf(1.0f, t));
  return t * t * (3.0f - 2.0f * t);
}

// The value of the last key passed: a clip whose keys are all stepped.
static float anim_step(const float (*pts)[2], int count, float t) {
  int i = 0;
  while (i + 1 < count && t >= pts[i + 1][0]) ++i;
  return pts[i][1];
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

#define LANE_H_D 264.0f
#define LANE_LEFT_D 498.0f
#define NOTE 192.0f

// A lane as a frame shows it.
typedef struct {
  const OtpvSeat* seat;
  const LanePlace* at;
  float judge_dx, judge_dy, judge_x, judge_y;
  int face;         // 0 Rest, 1 Open, 2 Angry, 3 Closed
  int moves;        // PlayScene.UpdatePlayVisuals shows nothing of the chart before its clock starts
  LaneClock clock;
  int behind;       // PlayerLane.Remote
  float fade;       // PlayerLane.PartnerFade
} LaneShown;

// NoteLaneRenderer.Render's `alive`: the route shown, #SUDDEN's appearance, and only a hit removes a
// note: a drumroll resolved at its tail and a note missed by timeout scroll on out of the lane.
static int note_alive(const OtpvGame* g, const LaneShown* l, const OtpvNote* n) {
  const OtpvSeat* const seat = l->seat;
  const int preview = g->paused && g->practice_mode && !g->practice.rewinding;
  if (n->skipped && !preview) return 0;  // PracticeMode.Notes: the preview alone shows them
  // The preview goes both ways: a balloon is there again before its end, and does not stay at the judge after it.
  if (preview && (n->kind == OTPV_NOTE_BALLOON || n->kind == OTPV_NOTE_KUSUDAMA) && g->song_ms > n->end_ms) return 0;
  if (seat->opt_display || n->kind == OTPV_NOTE_ADLIB) return 0;  // ドロン hides the notes, not the bars
  const int drumroll = n->kind == OTPV_NOTE_ROLL || n->kind == OTPV_NOTE_BIG_ROLL;
  if (n->state != 0 && !n->skipped && !n->missed && !drumroll) return 0;
  // ChartNote.SuddenHidesRoll: an appearance without a move time hides long notes.
  if (n->sudden_show < 1e29 && n->sudden_move >= 1e29 && note_is_long(n)) return 0;
  if (g->song_ms < n->time_ms - n->sudden_show * 1000.0) return 0;
  // A partner's: a balloon goes at its tail, and a branch that is not decided yet is left out (NoteLaneRenderer.Reads).
  if (l->fade > 0.0f)
    return !(kind_of(g, n) == OTPV_NOTE_BALLOON && g->song_ms > n->end_ms) && branch_active(&seat->chart, n->branch, n->route);
  return branch_shown(&seat->chart, &seat->branch, n->branch, n->route);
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


static void draw_kusudama(const OtpvGame* g) {
  if (!g->kusudama_active || !g->seats[0].has_chart) return;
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
  trimmed_cel(kp, 0, 0, 960.0f - w * 0.5f, -1527.0f + 936.0f - h * 0.5f + drop, w, h, tint);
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
  if (shown >= 0.33333f && popped < 0.0f && kusudama_left(g) > 0) {
    char kb[16];
    const int kn = snprintf(kb, sizeof kb, "%d", kusudama_left(g));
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

// As the user asked, unlike upstream: with two lanes the words stay in both until the cover is shut. Only the clear's
// go before that, with the last two frames of its clip; the others keep their own. The clear's picture at frame 89,
// once the flash is gone, is that at 161, after the last sparkle: what is between comes again.
#define CLEAR_AGAIN_FROM (89.0f / 60.0f)
#define CLEAR_AGAIN_TO (161.0f / 60.0f)
static int ending_waits(const OtpvGame* g, int crown) { return crown == 1 && g->second; }
static float ending_clip_sec(const OtpvGame* g, int crown, float t) {
  if (!ending_waits(g, crown) || t < CLEAR_AGAIN_TO) return t;
  return CLEAR_AGAIN_FROM + fmodf(fminf(t, g->ending_duration) - CLEAR_AGAIN_FROM, CLEAR_AGAIN_TO - CLEAR_AGAIN_FROM);
}
// Its dancers would stand still all that time. They are the full combo's pictures: they hop when those do there,
// which both of the longer clips have at the same frames. How far up they are, and `*tall` their height.
static float ending_hop(const char* sprite, float t, float* tall) {
  const OtpvEndClip* const clip = &otpv_end_clips[2];
  *tall = 1.0f;
  if (t < CLEAR_AGAIN_TO || (strcmp(sprite, "game/ending/clear_s178.png") && strcmp(sprite, "game/ending/clear_s180.png"))) return 0.0f;
  for (int li = 0; li < OTPV_END_NLAYERS; ++li) {
    const int sp = (int)otpv_ending_sample(clip, li, OTPV_END_CH_SPRITE, t);
    if (otpv_ending_sample(clip, li, OTPV_END_CH_ENABLED, t) < 0.5f || sp < 0 || strcmp(otpv_end_sprites[sp], sprite)) continue;
    *tall = otpv_ending_sample(clip, li, OTPV_END_CH_SCAY, t);
    return otpv_ending_sample(clip, li, OTPV_END_CH_POSY, t) + 12.0f;  // they stand at -12
  }
  return 0.0f;
}

// The sprite and the alpha of a layer at `t`, NULL for none.
static const char* ending_sprite(const OtpvGame* g, int crown, int layer, float t, float* alpha) {
  const OtpvEndClip* clip = &otpv_end_clips[crown & 3];
  if (otpv_ending_sample(clip, layer, OTPV_END_CH_ENABLED, t) < 0.5f) return NULL;
  const int sp = (int)otpv_ending_sample(clip, layer, OTPV_END_CH_SPRITE, t);
  if (sp < 0 || sp >= OTPV_END_NSPRITES) return NULL;
  *alpha = otpv_ending_sample(clip, layer, OTPV_END_CH_ALPHA, t);
  if (*alpha <= 0.004f) return NULL;
  const char* sprite = otpv_end_sprites[sp];
  if (!g->dan_mode) return sprite;
  // EndingView.ShowDan
  int number = 0;
  sscanf(sprite, crown ? "game/ending/clear_s%d" : "game/ending/fail_s%d", &number);
  if (crown && ((number >= 339 && number <= 359 && number % 2) || number == 420)) return NULL;
  if (!crown && number == 365) return "game/ending/dan_fail.png";
  if (!crown && number >= 367 && number <= 373) return "game/ending/dan_fail_drop.png";
  return sprite;
}

// Every other frame of a clip has a new picture. They are decoded this long before, from the last note on.
#define ENDING_AHEAD_SEC 0.6f
static void ending_ahead(const OtpvGame* g, const OtpvSeat* seat) {
  float t = g->ending_t, alpha;
  int crown = seat->ending_crown;
  if (!g->ending_active) {
    if (g->cover || g->paused || g->dan_mode || g->practice_mode || g->song_ms <= seat->chart.duration_ms) return;
    t = (float)((g->song_ms - ending_at_ms(g, seat)) / 1000.0);
    crown = crown_of(g, seat);
  }
  // A picture may be shown for a frame only: after a long one, look at those left out too.
  static float seen_to[OTPV_SEATS];
  float* const seen = &seen_to[seat - g->seats];
  const float to = t + ENDING_AHEAD_SEC, frame = 1.0f / 60.0f;
  if (to < 0) return;
  for (t = to > *seen && to - *seen < 8 * frame ? *seen + frame : to; ; t += frame) {
    if (t > to - 0.5f * frame) t = to;
    for (int li = 0; li < OTPV_END_NLAYERS; ++li) {
      const char* sprite = ending_sprite(g, crown, li, ending_clip_sec(g, crown, t), &alpha);
      if (sprite) skin_expect_too(sprite);
    }
    if (t >= to) break;
  }
  *seen = to;
}

static void draw_ending(const OtpvGame* g, const OtpvSeat* seat, const LanePlace* at) {
  // EndingView.cs / ClipSampler.cs: the clip's own 26 layers, switched on/off and faded by their
  // keyframes; there is no extra global fade and no black wipe (the result scene fades itself in).
  const float t = ending_clip_sec(g, seat->ending_crown, g->ending_t);
  const OtpvEndClip* clip = &otpv_end_clips[seat->ending_crown & 3];
  for (int li = 0; li < OTPV_END_NLAYERS; ++li) {
    float a;
    const char* sprite = ending_sprite(g, seat->ending_crown, li, t, &a);
    GfxTexture* tex = sprite ? skin_get(sprite) : NULL;
    if (!tex) continue;
    // RectTransform: rect = sizeDelta * localScale, placed by anchoredPosition around the pivot,
    // rotated by localEulerAngles.z; the Image stretches the sprite into the rect.
    float w = otpv_ending_sample(clip, li, OTPV_END_CH_SIZEW, t) *
              otpv_ending_sample(clip, li, OTPV_END_CH_SCAX, t);
    float h = otpv_ending_sample(clip, li, OTPV_END_CH_SIZEH, t) *
              otpv_ending_sample(clip, li, OTPV_END_CH_SCAY, t);
    if (fabsf(w) < 0.5f || fabsf(h) < 0.5f) continue;  // the confetti turns over: its scale goes below zero
    const float px = otpv_ending_sample(clip, li, OTPV_END_CH_POSX, t);
    float py = otpv_ending_sample(clip, li, OTPV_END_CH_POSY, t);
    if (ending_waits(g, seat->ending_crown)) {
      float tall;
      py += ending_hop(sprite, fminf(g->ending_t, g->ending_duration), &tall);  // on the floor under the cover
      h *= tall;
    }
    const float pvx = otpv_ending_sample(clip, li, OTPV_END_CH_PIVX, t);
    const float pvy = otpv_ending_sample(clip, li, OTPV_END_CH_PIVY, t);
    const float th = otpv_ending_sample(clip, li, OTPV_END_CH_ROT, t) * 0.0174532924f;
    const float cs = cosf(th), sn = sinf(th);
    // Unity local corners about the pivot (y up), then into the 1920x1080 design (y down).
    const float ox = OTPV_END_ROOT_X + px, oy = OTPV_END_ROOT_Y + (at->top - LANES[0].top) - py;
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
static void draw_branch_lane(const OtpvGame* g, const OtpvSeat* seat, float lane_top, uint32_t background) {
  static const char* const labels[3] = {"game/branch/normal.png", "game/branch/expert.png",
                                        "game/branch/master.png"};

  static const float previous_a[3][2] = {{0.0f, 1.0f}, {0.1f, 1.0f}, {0.233f, 0.0f}};
  static const float current_a[3][2] = {{0.0f, 0.0f}, {0.1f, 0.0f}, {0.233f, 1.0f}};
  static const float background_a[3][2] = {{0.0f, 0.0f}, {0.1f, 0.0f}, {0.1665f, 1.0f}};  // of its 0.5
  static const float badge_a[4][2] = {{0.0f, 0.0f}, {0.116f, 1.0f}, {1.276f, 1.0f}, {1.392f, 0.0f}};
  static const float badge_s[3][2] = {{0.0f, 1.0f}, {0.116f, 1.2f}, {0.232f, 1.0f}};
  const float t = seat->lane_animating ? (float)((g->song_ms - seat->lane_changed_ms) * 0.001) : 10.0f;
  const float dir = seat->lane_route > seat->lane_prev_route ? 1.0f : -1.0f;
  // Each move slows down to a stop: previousOffset 0 -> 30 -> -75, currentOffset 105 -> 0.
  const float out = fminf(1.0f, t / 0.1f), in = fminf(1.0f, fmaxf(0.0f, t - 0.1f) / 0.133f);
  const float slow_out = out * (2.0f - out), slow_in = in * (2.0f - in);
  const float previous_y = 30.0f * slow_out - 105.0f * slow_in, current_y = 105.0f * (1.0f - slow_in);
  const float label_y = lane_top + 64.5f;

  if (seat->lane_route != OTPV_ROUTE_NORMAL) {
    const uint32_t a = (uint32_t)((float)(background >> 24) * anim_curve(background_a, 3, t) + 0.5f);
    sel_tex(seat->lane_route == OTPV_ROUTE_MASTER ? "game/branch/master_bg.png" : "game/branch/expert_bg.png",
            498.0f, lane_top + 7.0f, 1422.0f, 200.0f, OTPV_RGBA(255, 255, 255, a));
  }
  if (seat->lane_animating) {
    const float s = anim_curve(badge_s, 3, t);
    sel_tex(dir > 0.0f ? "game/branch/level_up.png" : "game/branch/level_down.png", 376.5f - 132.0f * s,
            lane_top - 42.0f - 42.0f * s, 264.0f * s, 84.0f * s,
            OTPV_RGBA(255, 255, 255, (uint32_t)(255.0f * anim_curve(badge_a, 4, t) + 0.5f)));
    if (t < 0.233f)
      sel_tex(labels[seat->lane_prev_route], 1606.5f, label_y + dir * previous_y, 264.0f, 84.0f,
              OTPV_RGBA(255, 255, 255, (uint32_t)(255.0f * anim_curve(previous_a, 3, t) + 0.5f)));
  }
  sel_tex(labels[seat->lane_route], 1606.5f, label_y + dir * current_y, 264.0f, 84.0f,
          OTPV_RGBA(255, 255, 255, (uint32_t)(255.0f * anim_curve(current_a, 3, t) + 0.5f)));
}

static void show_lane(const OtpvGame* g, const OtpvSeat* seat, LaneShown* l) {
  l->seat = seat;
  l->at = &LANES[is_below(g, seat)];
  l->behind = is_second(g, seat) && g->second->behind;
  l->fade = is_second(g, seat) ? g->second->fade : 0.0f;
  const double now_ms = g->song_ms;
  double judge_dx = 0.0, judge_dy = 0.0;
  chart_judge_shift(&seat->chart, now_ms, &judge_dx, &judge_dy);
  l->judge_dx = (float)judge_dx;
  l->judge_dy = (float)judge_dy;
  l->judge_x = 618.0f + l->judge_dx;
  l->judge_y = l->at->top + 110.0f + l->judge_dy;
  // NoteExpression.cs Frame(beat, combo, openStart, fastStart, angryStart): below 10 combo the
  // notes rest; each tier (10/50/100) starts on its threshold note's beat rounded up and every
  // note opens and closes its mouth together -- per 2 beats at 10 combo, per 4 at 50 and 100
  // (the 100-combo open face is the angry one). The beat is PlaySession.BeatAt.
  int face = 0;
  {
    const double beat = branch_beat_at(&seat->chart, now_ms);
    double start = 0.0; int per_beat = 0, tier_face = 0;
    if (own_combo(seat) >= 100 && !isnan(seat->expr_angry_start) && beat >= seat->expr_angry_start) {
      start = seat->expr_angry_start; per_beat = 4; tier_face = 2;
    } else if (own_combo(seat) >= 50 && !isnan(seat->expr_fast_start) && beat >= seat->expr_fast_start) {
      start = seat->expr_fast_start; per_beat = 4; tier_face = 1;
    } else if (own_combo(seat) >= 10 && !isnan(seat->expr_open_start) && beat >= seat->expr_open_start) {
      start = seat->expr_open_start; per_beat = 2; tier_face = 1;
    }
    if (per_beat > 0) {
      const int step = (int)floor((beat - start + 1e-7) * per_beat);
      face = (step % 2 == 0) ? tier_face : 3;
    }
  }
  l->face = face;
  l->moves = seat->has_chart && g->song_running;
  if (l->moves) l->clock = lane_clock(&seat->chart, now_ms, (seat->opt_speed > 0) ? (float)seat->opt_speed / 10.0f : 1.0f);
}

static int on_lane(int x, int y) { return (float)x >= LANE_LEFT_D && (float)y >= LANES[0].top && (float)y < LANES[0].top + LANE_H_D; }

// What a finger there drags the lane by: the nearest note in sight that moves, else the nearest bar line, else the chart
// itself.
static LaneHold held_on_lane(const OtpvGame* g, int x, int y) {
  const OtpvSeat* const seat = &g->seats[0];
  const double speed = seat->opt_speed > 0 ? seat->opt_speed / 10.0 : 1.0;
  LaneHold hold = scrub_hold(0, 0, 1.0, branch_bpm_at(&seat->chart, g->song_ms), speed, -1e30);
  LaneShown l;
  float nearest = 1e30f;
  show_lane(g, seat, &l);
  for (int i = 0; i < seat->chart.note_count; ++i) {
    const OtpvNote* n = &seat->chart.notes[i];
    float at_x, at_y, tail_x, tail_y;
    if (!note_alive(g, &l, n)) continue;
    const double still_ms = n->sudden_move < 1e29 ? n->time_ms - trunc(n->sudden_move * 1000.0) : -1e30;
    if (l.clock.ms < still_ms) continue;
    note_place(&l.clock, n, &at_x, &at_y, &tail_x, &tail_y);
    if ((n->kind == OTPV_NOTE_BALLOON || n->kind == OTPV_NOTE_KUSUDAMA) && at_x < 0 && g->song_ms >= n->time_ms) continue;  // it waits at the judge
    const float left = l.judge_x + fminf(at_x, tail_x), right = l.judge_x + (note_is_long(n) ? fmaxf(at_x, tail_x) : at_x);
    const float from = note_is_long(n) ? left : right;
    if (right < LANE_LEFT_D - NOTE * 0.5f || from > 1920 + NOTE * 0.5f) continue;
    const float dx = (float)x < from ? from - (float)x : (float)x > right ? (float)x - right : 0, dy = l.judge_y + at_y - (float)y;
    if (dx * dx + dy * dy >= nearest) continue;
    nearest = dx * dx + dy * dy;
    hold = scrub_hold(n->scroll_mode, n->branch < 0 ? 0 : n->route, n->scroll, n->bpm, speed, still_ms);
  }
  if (nearest < 1e30f) return hold;
  for (int i = 0; i < seat->chart.bar_count; ++i) {
    const OtpvBar* b = &seat->chart.bars[i];
    const int route = b->branch < 0 ? 0 : b->route;
    float at_x, at_y;
    if (!b->visible || !branch_shown(&seat->chart, &seat->branch, b->branch, b->route)) continue;
    lane_place(&l.clock, b->scroll_mode, b->scroll, b->scroll_y, b->bpm, route, b->time_ms, b->clock16, b->time_ms, b->clock16, 0.0, &at_x, &at_y);
    at_x += l.judge_x;
    if (at_x < LANE_LEFT_D || at_x > 1920 || fabsf(at_x - (float)x) >= nearest) continue;
    nearest = fabsf(at_x - (float)x);
    hold = scrub_hold(b->scroll_mode, route, b->scroll, b->bpm, speed, -1e30);
  }
  return hold;
}

// The two Dons beside their lanes, or, `held`, those that stand at a balloon.
static void draw_dons(const OtpvGame* g, const LaneShown* lanes, int count, int held) {
  for (int i = 0; i < count; ++i) {
    don_of(g, lanes[i].seat);
    if (don3d_holding_balloon() == held) don3d_draw();
  }
  don_done();
}

#ifdef OTPV_ROOMS
// The scoreboard begins past the judge counter and the rim of the player's own card.
static float cards_from(const OtpvGame* g) { return g->own.judge_counter ? 396 + 200 * 0.9f + 16 : 0; }
#endif

#define PLAY_TITLE 57.0f
#define PLAY_SUBTITLE 36.0f
static float play_title_room(const OtpvGame* g) {
  float room = 1170;
#ifdef OTPV_ROOMS
  if (in_round(g)) room = fminf(room, 1878 - 20 - room_play_cards_end(&g->round, cards_from(g)));
#endif
  (void)g;
  return room;
}

static void draw_play_title(const OtpvGame* g, const LaneShown* lanes, int count) {
  // Song title / subtitle top-right
  if (g->dan_mode) dan_draw_exams(g);
  if (song_played(g)) {
    const OtpvSongEntry* s = song_played(g);
    const char* lines[]={s->title,g->dan_mode ? visible_subtitle(s->subtitle) : play_subtitle(g, s)};
    for (int j = 0; j < 2 && g->dan_mode; ++j)
      dan_text(1878, 2, j ? 126 : 63, DAN_TEXT_MIDDLE, j ? 33 : 57, 1113, WHITE, lines[j]);
    const float room = play_title_room(g);
    for(int j=0;j<2 && !g->dan_mode;++j) {
      float size=j?PLAY_SUBTITLE:PLAY_TITLE;
      float w=fminf(room,sel_text_width(size,lines[j]));
      sel_text_fit(1878-w/2,j?125:66,size,room,WHITE,1,lines[j]);
    }
    // 3D Don (DonLaneDriver): its 640x640 area stands at lane (248,29) = design (-72,-207),
    // drawn over the header and under the lane. While it holds a balloon it moves to the
    // balloon spot above the lane and is drawn after the lane foreground (see below).
    draw_dons(g, lanes, count, 0);
    if (!has_pause(g)) return;
    // RoundButton.Over(pauseButton).DrawPause: 80 units of its own on 48 at scale 1.5, from (24,0) on.
    const float cx = 60.0f, cy = 36.0f, u = 0.9f;
    const uint32_t rim = OTPV_RGB(0x1A, 0x1A, 0x1A);
    panel_dot(cx, cy + 5 * u, 80 * u, 80 * u, OTPV_RGBA(0, 0, 0, 89));
    panel_dot(cx, cy, 80 * u, 80 * u, rim);
    panel_dot(cx, cy, 70 * u, 70 * u, WHITE);
    panel_box(cx - 15 * u, cy - 16 * u, 10 * u, 32 * u, 3 * u, rim);
    panel_box(cx + 5 * u, cy - 16 * u, 10 * u, 32 * u, 3 * u, rim);
  }
}

static void draw_lane(const OtpvGame* g, const LaneShown* l) {
  const OtpvSeat* const seat = l->seat;
  const float LANE_TOP_D = l->at->top;
  const double now_ms = g->song_ms;
  // Lane strip. #LANE_ALPHA (PlayerLane.ShowLaneAlpha) fades it together with the tints drawn on it,
  // the branch route's and GOGO's; the notes, the judge circle and the HUD stay.
  const float lane_alpha = (float)branch_lane_alpha_at(&seat->chart, now_ms);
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

  if (seat->chart.has_branch) draw_branch_lane(g, seat, LANE_TOP_D, half_tint);

  if (seat->gogo_active) {
    static const float gogo_h[2][2] = {{0.0f, 0.0f}, {0.1334f, 1.0f}};
    const float gh = 195.0f * anim_curve(gogo_h, 2, seat->gogo_timer);
    if (gh > 0.5f) {
      sel_tex("game/gogo_time/lane_effect.png", 496.0f, LANE_TOP_D + 109.5f - gh * 0.5f,
              1424.0f, gh, half_tint);
    }
  }

  // Judge circle
  dtex_r("game/lane/lane_hit_circle.png", l->judge_x - 108.0f, l->judge_y - 108.0f, 216.0f, 216.0f);

  // GOGO fire (8 cels of 440x440 in a 4x2 sheet, UI Additive.mat). GogoEntry.anim: in 0.03334 s, smoothly,
  // from scale 1.351 to 3.474 and alpha .699 to .82; from 0.06668 to 0.3334 back, the scale slowing down.
  if (seat->gogo_active) {
    const float t = seat->gogo_timer;
    const float in = smooth01(t / 0.03334f), back = fminf(1.0f, fmaxf(0.0f, (t - 0.06668f) / 0.26672f));
    const float side = 440.0f * (1.351f + 2.123f * in * (1.0f - back) * (1.0f - back));
    const float fa = 0.699f + 0.121f * in * (1.0f - smooth01(back));
    const int cel = ((int)(t / 0.03334f)) % 8;
    // NoteLane.prefab GogoEffects/Fire: 440x440 about (626,-109), moved along by PlayerLane.ShiftJudge.
    gfx_set_blend(GFX_BLEND_ADD);
    trimmed_cel("game/gogo_time/fire.png", cel % 4, cel / 4, 626.0f + l->judge_dx - side * 0.5f,
                LANE_TOP_D + 109.0f + l->judge_dy - side * 0.5f, side, side, white_a(fa));
    gfx_set_blend(GFX_BLEND_ALPHA);
  }

  // Fireworks under the lane when GOGO starts (30 frames at 60 fps, six positions).
  if (seat->gogo_timer >= 0.0f && seat->gogo_timer < 0.5f) {
    const int cel = (int)(seat->gogo_timer / 0.01667f);
    if (cel >= 0 && cel < 30) {
      char epath[64];
      snprintf(epath, sizeof epath, "game/gogo_time/explosion/explosion_%d.png", cel);
      // NoteLane.prefab GogoEffects/Explosions/Burst0..5: (152,-729) (480,-726) (800,-726)
      // (1120,-726) (1440,-726) (1768,-729), 392x762 pivot centre, under Explosions (0,276).
      // Relative to the lane top-left: centres y 729 (ends) / 726 (middle), x 152..1768. The lower lane's are 264 lower.
      static const float px[6] = {152.0f, 480.0f, 800.0f, 1120.0f, 1440.0f, 1768.0f};
      // They lean outward, anticlockwise turns above zero, and the right two are mirrored.
      static const float py[6] = {729.0f, 726.0f, 726.0f, 726.0f, 726.0f, 729.0f};
      static const float turn[6] = {-11.775f, -5.888f, 0.0f, 0.0f, 5.888f, 11.775f};
      GfxTexture* burst = skin_get(epath);
      const float bw = burst ? (float)gfx_texture_width(burst) : 0, bh = burst ? (float)gfx_texture_height(burst) : 0;
      for (int i = 0; i < 6 && burst; ++i)
        turned_uv(epath, 0, 0, bw, bh, px[i], py[i] + (l->at->flipped ? 264.0f : 0.0f), i < 4 ? 2.0f * bw : -2.0f * bw, 2.0f * bh, 0.5f, turn[i], WHITE);
    }
  }
}

// Bar lines and notes (NoteScroll.cs). NoteLane.prefab masks nothing: what is left of the lane goes
// under the player's cover, and a note moved up or down leaves the lane.
static void draw_lane_bars(const LaneShown* l) {
  const OtpvSeat* const seat = l->seat;
  const float judge_x = l->judge_x, judge_y = l->judge_y;
  if (seat->hit_timer > 0.0f) {
    const float t = 0.35f - seat->hit_timer;
    const int big = note_is_big(seat->last_hit_kind);
    const char* f = (seat->hit_judge == 1)
                        ? (big ? "game/hit_effect/hit_effect_good_big.png" : "game/hit_effect/hit_effect_good.png")
                        : (big ? "game/hit_effect/hit_effect_ok_big.png" : "game/hit_effect/hit_effect_ok.png");
    // HitFace.anim (upstream a7a5480): alpha 1 at the hit, linear to 0 at 0.2833 s, clip ends.
    if (t < 0.2833f) {
      const float a = 1.0f - t / 0.2833f;
      dtex_uv(f, 0.0f, 0.0f, 216.0f, 216.0f, judge_x - 108.0f, judge_y - 108.0f, 216.0f, 216.0f,
              OTPV_RGBA(255, 255, 255, (uint32_t)(a * 255.0f)));
    }
  }

  if (!l->moves) return;
  const LaneClock clock = l->clock;
  for (int i = 0; i < seat->chart.bar_count; ++i) {
    const OtpvBar* b = &seat->chart.bars[i];
    if (!b->visible || !branch_shown(&seat->chart, &seat->branch, b->branch, b->route)) continue;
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
}

// NoteLaneRenderer.Fade: how much of a note is left on the lane of a partner, whose strikes come later than it reaches
// the judge. (dx, dy) from there.
static float note_shade(const OtpvGame* g, const LaneShown* l, const OtpvNote* n, float dx, float dy) {
  if (l->fade <= 0.0f || note_is_long(n)) return 1.0f;
  if (g->song_ms >= n->time_ms) return 0.0f;
  return powf(fminf(1.0f, sqrtf(dx * dx + dy * dy) / l->fade), 1.8f);  // LinearBlend
}

// NoteLaneRenderer.Struck: a ball that is up is drawn instead of its note, whoever hit it.
static int note_struck(const OtpvGame* g, const OtpvSeat* seat, const OtpvNote* n) {
  if (n->roll_hits) return 1;
  if (!g->balls.count || n->kind != OTPV_NOTE_KUSUDAMA) return 0;
  const int of = ball_of(&g->balls, is_second(g, seat), (int)(n - seat->chart.notes));
  return of >= 0 && g->balls.balls[of].hits > 0;
}

static void draw_lane_notes(const OtpvGame* g, const LaneShown* l) {
  const OtpvSeat* const seat = l->seat;
  const float judge_x = l->judge_x, judge_y = l->judge_y;
  const double now_ms = g->song_ms;
  const int face = l->face;
  const LaneClock clock = l->clock;
  for (int i = seat->chart.note_count-1; i >= 0; --i) {
    const OtpvNote* n = &seat->chart.notes[i];
    if (!note_alive(g, l, n)) continue;
    const int kind = kind_of(g, n);
    float x, ny, tail_x, tail_y;
    note_place(&clock, n, &x, &ny, &tail_x, &tail_y);
    const uint32_t tint = white_a(note_shade(g, l, n, x, ny));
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
    if (kind == OTPV_NOTE_BALLOON || kind == OTPV_NOTE_KUSUDAMA) {
      float cx = now_ms >= n->time_ms ? judge_x : (float)x;
      if (now_ms >= n->time_ms) ny = judge_y;
      float shift = kind == OTPV_NOTE_BALLOON ? NOTE*12/128 : 0;
      if (!n->roll_hits && shift) {
        atlas_sprite(NOTES_ATLAS,"BalloonTail",cx+NOTE*.5f-shift,ny-NOTE*.5f,WHITE);
      }
      if (shift || !note_struck(g, seat, n))
        atlas_sprite(NOTES_ATLAS,face_sprite(shift ? "Note7" : "Note9", face, 0),cx-NOTE*.5f-shift,ny-NOTE*.5f,WHITE);
      continue;
    }
    if (head) {
      atlas_sprite(NOTES_ATLAS, face_sprite(head, face, note_is_big(n->kind)), (float)x - NOTE * 0.5f,
                   ny - NOTE * 0.5f, tint);
      // PracticeTimingReview: what the last attempt made of it, over the paused lane
      if (g->paused && g->own.practice_review && !g->practice.rewinding && i < g->practice.reviewed &&
          (g->practice.review[i].timed || g->practice.review[i].missed)) {
        const double off = g->practice.review[i].offset_ms;
        const int missed = g->practice.review[i].missed;
        char text[16];
        snprintf(text, sizeof text, "%s%d", off < 0 ? "-" : "+", (int)(fabs(off) + 0.5));
        sel_text_c((float)x, ny + (off < 0 && !missed ? 72.0f : -72.0f), 26,
                   missed ? OTPV_RGB(200, 200, 200) : off < 0 ? OTPV_RGB(55, 155, 255) : off > 0 ? OTPV_RGB(255, 75, 65) : WHITE,
                   1, missed ? "×" : text);
      }
      continue;
    }
    const char* head_name = "Note5";
    if (n->kind == OTPV_NOTE_BIG_ROLL) head_name = "Note6";
    if (n->kind == OTPV_NOTE_ROLL || n->kind == OTPV_NOTE_BIG_ROLL) {
      const char* body = (n->kind == OTPV_NOTE_BIG_ROLL) ? "RollBodyBig" : "RollBodySmall";
      const char* tail = (n->kind == OTPV_NOTE_BIG_ROLL) ? "RollTailBig" : "RollTailSmall";
      const SpriteRect* rb = note_sprite(body);
      const SpriteRect* rt = note_sprite(tail);
      // NoteLaneRenderer: the strip is span + size.y/128 wide (drumroll_width_offset overlap).
      float direction, span;
      const float turn = roll_turn(tail_x - x, tail_y - ny, &direction, &span);
      // Upstream reads the atlas by the point (its .meta: filterMode 0). Taken from the middle of its first column to
      // the middle of its last, the stretched strip has nothing of what lies beside it there.
      if (rb)
        turned_uv(NOTES_ATLAS, rb->x + 0.5f, rb->y, rb->w - 1.0f, rb->h, x, ny, direction * (span + NOTE / 128.0f), NOTE, 0, turn, WHITE);
      if (rt)
        turned_uv(NOTES_ATLAS, rt->x, rt->y, rt->w, rt->h, tail_x, tail_y, direction * rt->w, NOTE, 0, turn, WHITE);
    }
    atlas_sprite(NOTES_ATLAS, face_sprite(head_name, face, n->kind == OTPV_NOTE_BIG_ROLL),
                 (float)x - NOTE * 0.5f, ny - NOTE * 0.5f, WHITE);
  }
}

// Draw all moji captions after notes so neighbouring notes never cover them.
static void draw_lane_moji(const OtpvGame* g, const LaneShown* l) {
  const OtpvSeat* const seat = l->seat;
  const float judge_x = l->judge_x, judge_y = l->judge_y;
  const double now_ms = g->song_ms;
  const LaneClock clock = l->clock;
  for (int i = seat->chart.note_count-1; i >= 0; --i) {
    const OtpvNote* n = &seat->chart.notes[i];
    if (!note_alive(g, l, n)) continue;
    float x, y, tail_x, tail_y;
    note_place(&clock, n, &x, &y, &tail_x, &tail_y);
    const uint32_t tint = white_a(note_shade(g, l, n, x, y));
    if (n->kind == OTPV_NOTE_BALLOON || n->kind == OTPV_NOTE_KUSUDAMA) {
      if (note_struck(g, seat, n)) continue;
      if (now_ms >= n->time_ms) x = y = 0.0f;
    }
    note_caption(n, kind_of(g, n) == n->kind ? n->moji : MOJI_BALLOON, tint, judge_x + x, judge_y + y, judge_x + tail_x, judge_y + tail_y);
  }
}

static void draw_lane_front(const OtpvGame* g, const LaneShown* l) {
  const OtpvSeat* const seat = l->seat;
  const float LANE_TOP_D = l->at->top;
  const float judge_x = l->judge_x, judge_y = l->judge_y;
  const double now_ms = g->song_ms;
  // Left cover, difficulty emblem, hit ring, drum (DrumSqueeze.anim + mirrored right-half flashes)
  if (g->dan_mode) dan_draw_doors(g);
  dtex_r(g->dan_mode ? "game/lane/dan_lane_cover.png" : l->at->cover, 0.0f, LANE_TOP_D, 498.0f, 264.0f);
  {
    const char* bd[LANE_BADGES];
    const int nb = lane_badges(seat, bd);
    for (int i = 0; i < nb; ++i) {
      GfxTexture* bt = skin_get(bd[i]);
      if (!bt) continue;
      const float y = 77.0f + (float)(i / 3) * 44.0f, h = (float)gfx_texture_height(bt);
      dtex_r(bd[i], 170.0f + (float)(i % 3) * 44.0f, LANE_TOP_D + (l->at->flipped ? 271.0f - y - h : y),
             (float)gfx_texture_width(bt), h);
    }
  }
  {
    GfxTexture* ld = skin_get("game/lane/lane_difficulty.png");
    if (ld) {
      const int cid = (seat->has_chart && seat->chart.course_id >= 0 && seat->chart.course_id <= 4) ? seat->chart.course_id : 3;
      cel_uv("game/lane/lane_difficulty.png", 0.0f, (float)cid * 96.0f, 132.0f, 96.0f, 29.0f, l->at->difficulty, 132.0f,
             96.0f, WHITE);
    }
  }
  // Outer hit ring, over the cover and under the drum (LaneForeground; HitRing.prefab uses UI Additive.mat): 4 cels of 336x336, first 0.2 s.
  if (seat->hit_timer > 0.0f) {
    const float t = 0.35f - seat->hit_timer;
    const int big = note_is_big(seat->last_hit_kind);
    // HitRingGood/Ok: 0.2 s clip, cels at 0/0.0545/0.0727/0.0909, alpha 1 to 0.1667 then to 0.
    // HitRingGoodBig/OkBig: 0.25 s clip, cels at 0/0.04/0.06/0.08, alpha 1 to 0.15 then to 0.
    const float ring_dur = big ? 0.25f : 0.2f;
    if (t < ring_dur) {
      const char* sheet;
      if (seat->hit_judge == 1)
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
      trimmed_cel(sheet, cel, 0, judge_x - rw * 0.5f, judge_y - rw * 0.5f, rw, rw, OTPV_RGBA(255, 255, 255, (uint32_t)(a * 255.0f)));
      gfx_set_blend(GFX_BLEND_ALPHA);
    }
  }
  // HitRingView rays: a large hit adds radial flashes -- first 0..0.1167 s (.575 -> 1, fading),
  // then a good-only echo 0.1..0.3 s (.247 -> .856). outer_effect_good/ok.png. A small note's ring
  // that follows leaves them.
  {
    const float t = (float)((now_ms - seat->ray_ms) * 0.001);
    if (t >= 0.0f && t < 0.3f) {
      const char* ray = seat->ray_good ? "game/hit_effect/outer_effect_good.png"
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
      if (seat->ray_good && t >= 0.1f && t < 0.3f) {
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
    // never scales -- DrumSqueeze belongs to the bottom touch DrumPad, which is drawn
    // over it. The don/ka overlays are LaneViews.drumFlashes: each plays DrumFlash.anim (enabled for
    // 0.12 s) from its own hit; the right pair is the left's mirrored.
    const float dx = 262.0f, dy = LANE_TOP_D - 18.0f, dw = 276.0f, dh = 304.0f;
    dtex_r("game/lane/drum.png", dx, dy, dw, dh);
    if (seat->flash_l_don > 0.0f) dtex_r("game/lane/drum_don.png", dx, dy, dw, dh);
    if (seat->flash_r_don > 0.0f) sel_flip("game/lane/drum_don.png", dx, dy, dw, dh, 1, WHITE);
    if (seat->flash_l_ka > 0.0f) dtex_r("game/lane/drum_kat.png", dx, dy, dw, dh);
    if (seat->flash_r_ka > 0.0f) sel_flip("game/lane/drum_kat.png", dx, dy, dw, dh, 1, WHITE);
  }

  // Combo
  if (seat->combo >= 10) {
    const char* sheet = (seat->combo >= 100) ? "game/combo/counter_gold.png"
                      : (seat->combo >= 50) ? "game/combo/counter_100.png"
                      : "game/combo/counter.png";
    char buf[16];
    snprintf(buf, sizeof buf, "%d", seat->combo);
    const int n = (int)strlen(buf);
    GfxTexture* ct = skin_get(sheet);
    if (ct) {
      const float st = TEXT_STRETCH_SEC - seat->combo_pop;
      const float grown = text_stretch(st);
      for (int i = 0; i < n; ++i) {
        const int d = buf[i] - '0';
        const float lx = 401.0f - (float)n * 26.0f + (float)i * 52.0f - 6.0f;
        gfx_texture_draw_uv(ct, (float)d * 64.0f, 0.0f, 64.0f, 80.0f, DSX(lx),
                            DSY(LANE_TOP_D + 58.0f - grown), DSW(64.0f), DSH(80.0f + grown), WHITE);
      }
    }
    dtex_r(seat->combo >= 100 ? "game/combo/combo_100_ja.png" : "game/combo/combo_ja.png",
           320.0f, LANE_TOP_D + 136.0f, 160.0f, 40.0f);
    // ComboGlimmer.anim: 3 staggered rows of gleams rising over combo >= 100, Images without a material.
    if (seat->combo >= 100) {
      static const float gl_pos[3][2] = {{17.5f, 0.0f}, {-20.0f, 30.0f}, {55.0f, 30.0f}};
      static const float gl_a[2][2] = {{0.086f, 1.0f}, {0.25f, 0.0f}};
      const double sec = fmax(0.0, chart_song_ms(g, seat) * 0.001);
      for (int row = 0; row < 3; ++row) {
        const float t = (float)fmod(sec - (double)row / 6.0 + 6.0, 0.5);
        const float a = anim_curve(gl_a, 2, t);
        if (a <= 0.01f) continue;
        // ComboGlimmer.anim Row0/Rise: m_AnchoredPosition.y steps up a pixel every 1/60 s, to 14, and is 0
        // from 0.25 s on; rows 1/2 repeat it 1/6 s and 1/3 s later (the loop is 0.5 s).
        const float rise = t < 0.25f ? fminf(14.0f, floorf(60.0f * t + 0.002f)) : 0.0f;
        const uint32_t gt = OTPV_RGBA(255, 255, 255, (uint32_t)(a * 255.0f));
        for (int k = 0; k < 3; ++k) {
          sel_tex("game/combo/gleam.png", 320.0f + gl_pos[row][0] + (float)k * 52.0f,
                  LANE_TOP_D + 39.0f + gl_pos[row][1] - rise, 24.0f, 24.0f, gt);
        }
      }
    }
  }

  // Judge image (hit_effect/judge_*.png) over the judge (0.25 s, TextStretch upward pop).
  if (seat->judge_timer > 0.0f && seat->last_judge > 0) {
    const char* img = (seat->last_judge == 1) ? "game/hit_effect/judge_good.png"
                    : (seat->last_judge == 2) ? "game/hit_effect/judge_ok.png"
                    : "game/hit_effect/judge_bad.png";
    const float t = 0.25f - seat->judge_timer;
    const float h = 80.0f * (1.0f + text_stretch(t) / 80.0f);
    // JudgmentFade.anim (upstream): alpha holds 1 until 0.1667 s, then fades to 0 by 0.25 s.
    const float fade = (t < 0.1667f) ? 1.0f : fmaxf(0.0f, 1.0f - (t - 0.1667f) / 0.0833f);
    const uint32_t a = (uint32_t)(fade * 255.0f);
    sel_tex(img, judge_x - 72.0f, judge_y - 90.0f - h, 144.0f, h, OTPV_RGBA(255, 255, 255, a));
  }

  // Score
  placed_tex("game/lane/lane_score_cover.png", l->at, 0.0f, l->at->score_cover, 304.0f, 52.0f);
  {
    const int score = seat->score;
    char buf[16];
    snprintf(buf, sizeof buf, "%d", score < 0 ? 0 : score);
    const int n = (int)strlen(buf);
    GfxTexture* st = skin_get("game/lane/score_number.png");
    if (st) {
      const float stt = seat->score_pop_timer > 0.0f ? 0.45f - seat->score_pop_timer : 1.0f;
      const float grown = text_stretch(stt);
      for (int i = 0; i < n; ++i) {
        const int d = buf[i] - '0';
        const float lx = 255.0f - (float)n * 30.0f + (float)i * 30.0f;
        gfx_texture_draw_uv(st, (float)d * 56.0f, 0.0f, 56.0f, 64.0f, DSX(lx),
                            DSY(l->at->score - grown), DSW(56.0f), DSH(64.0f + grown), WHITE);
      }
    }
  }
}

static void draw_lane_hud(const OtpvGame* g, const LaneShown* l) {
  const OtpvSeat* const seat = l->seat;
  draw_flights(g, seat, l->at);
  if (g->practice_mode) draw_practice_hud(g);
  else if (g->own.judge_counter) draw_judge_counter(seat, l->at);
  // Combo called out on a scroll at 50 and each hundred (ComboAnnounceView).
  if (seat->combo_announce_timer > 0.0f) {
    const float t = 1.7667f - seat->combo_announce_timer;
    float a = (t < 0.1f) ? t / 0.1f : (t < 1.6667f ? 1.0f : (1.7667f - t) / 0.1f);
    if (a < 0.0f) a = 0.0f;
    if (a > 1.0f) a = 1.0f;
    const uint32_t tint = OTPV_RGBA(255, 255, 255, (uint32_t)(a * 255.0f));
    dtex_uv(l->at->announce_bg, 0.0f, 0.0f, 560.0f, 240.0f, 362.0f, l->at->announce, 560.0f, 240.0f, tint);
    char buf[16];
    snprintf(buf, sizeof buf, "%d", seat->combo_announce_val);
    const int n = (int)strlen(buf);
    const float scale = (n <= 3) ? 1.0f : (n == 4 ? 0.85f : 0.85f * 4.0f / (float)n);
    const float pitch = (n <= 3) ? 64.0f : (n == 4 ? 54.0f : 54.0f * 4.0f / (float)n);
    const float first = (n <= 3) ? (204.0f - 32.0f * (float)(n - 1))
                                 : (n == 4 ? 134.0f : 296.0f - 54.0f * 4.0f / (float)n * (float)(n - 1));
    const float text_x = (n <= 3) ? 392.0f : 398.0f;
    for (int i = 0; i < n; ++i) {
      const int d = buf[i] - '0';
      dtex_uv(l->at->announce_digit, 0.0f, (float)(d * 104), 104.0f, 104.0f,
              362.0f + first + pitch * (float)i - 52.0f * scale, l->at->announce + 68.0f, 104.0f * scale, 104.0f,
              tint);
    }
    dtex_uv("game/combo/announce_text.png", 0.0f, 0.0f, 123.0f, 46.0f,
            362.0f + text_x - 84.0f * scale, l->at->announce + 127.0f, 123.0f * scale, 46.0f, tint);
  }

  // Balloon swelling / pop bubble over judge (BalloonCounterView.cs). Unpopped: the body frame is
  // InflationFrames[min(5, hits*6/total)]; popped: frame 7 fading over PopFadeSeconds (166 ms).
  // An unpopped balloon and its counter vanish the moment its EndTime passes (is_balloon_active
  // is cleared by the long-note expiry above); only a popped one fades.
  if ((seat->is_balloon_active || seat->balloon_pop_timer > 0.0f) && seat->has_chart) {
    const float alpha = seat->is_balloon_active ? 1.0f : fmaxf(0.0f, seat->balloon_pop_timer / 0.166f);
    const uint32_t tint = OTPV_RGBA(255, 255, 255, (uint32_t)(alpha * 255.0f));
    const float jx = l->judge_dx, jy = l->judge_dy;
    int frame = 7;
    if (seat->is_balloon_active) {
      static const int map[6] = {0, 2, 3, 4, 5, 6};
      const int rem = seat->active_balloon_rem > 0 ? seat->active_balloon_rem : 0;
      const int total = seat->active_balloon_total;
      const int hits = total - rem;
      int stage = (total > 0 && hits > 0) ? (hits * 6 / total) : 0;
      if (stage > 5) stage = 5;
      frame = map[stage];
    }
    // BalloonCounterView.ShowTime: behind the chart the number stays until its end is judged, the body does not.
    if (!l->behind || seat->balloon_note < 0 || g->song_ms <= seat->chart.notes[seat->balloon_note].end_ms)
      dtex_uv("game/balloon/pop.png", (float)(frame % 3) * 384.0f, (float)(frame / 3) * 360.0f,
              384.0f, 360.0f, 645.0f + jx, l->at->balloon + jy, 384.0f, 360.0f, tint);
    sel_tex("game/balloon/bubble.png", 589.0f + jx, l->at->balloon - 172.0f + jy, 280.0f, 256.0f, tint);
    char bbuf[16];
    const int bn = snprintf(bbuf, sizeof bbuf, "%d", seat->is_balloon_active ? seat->active_balloon_rem : 0);
    GfxTexture* dt = skin_get("game/drumroll_counter/counter.png");
    if (dt) {
      const float grown = text_stretch(fmaxf(0.0f, 0.65f - seat->balloon_timer));
      for (int i = 0; i < bn; ++i) {
        const int d = bbuf[i] - '0';
        const float lx = 723.0f - (float)bn * 32.0f + (float)i * 64.0f;
        gfx_texture_draw_uv(dt, (float)d * 96.0f, 0.0f, 96.0f, 112.0f, DSX(lx + jx),
                            DSY(l->at->balloon - 99.0f + jy - grown), DSW(77.0f), DSH(90.0f + grown), tint);
      }
    }
  }
}

static void draw_roll_counter(const LaneShown* l) {
  const OtpvSeat* const seat = l->seat;
  if (seat->roll_counter_timer > 0.0f) {
    // DrumrollCounterView + DrumrollCounter.anim: alpha holds 1 until 2.532 s and fades over
    // the last 166 ms; the digits stretch via TextStretch.anim from the last hit.
    const float re = 2.698f - seat->roll_counter_timer;
    const float ra = re < 2.532f ? 1.0f : fmaxf(0.0f, (2.698f - re) / 0.166f);
    if (ra > 0.0f) {
      const uint32_t rtint = OTPV_RGBA(255, 255, 255, (uint32_t)(ra * 255.0f));
      sel_tex("game/drumroll_counter/bubble.png", 296.0f, l->at->drumroll, 464.0f, 272.0f, rtint);
      char buf[16];
      snprintf(buf, sizeof buf, "%d", seat->roll_counter);
      const int n = (int)strlen(buf);
      GfxTexture* dt = skin_get("game/drumroll_counter/counter.png");
      if (dt) {
        const float grown = text_stretch(re);
        for (int i = 0; i < n; ++i) {
          const int d = buf[i] - '0';
          const float lx = 520.0f - (float)n * 40.0f + (float)i * 80.0f;
          gfx_texture_draw_uv(dt, (float)d * 96.0f, 0.0f, 96.0f, 112.0f, DSX(lx),
                              DSY(l->at->drumroll + 56.0f - grown), DSW(96.0f), DSH(112.0f + grown),
                              rtint);
        }
      }
    }
  }
}

static void draw_score_adds(const OtpvGame* g, const LaneShown* l) {
  const OtpvSeat* const seat = l->seat;
  // ScoreAdditionView + ScoreAddition.anim: every score increase runs its own row (rows
  // overlap; 0.4467 s each). The digits are score_number's, tinted (0.996, 0.4, 0) orange,
  // right-aligned at x 255 above the score; horizontalOffset 30 -> 0 over the first .08 s,
  // verticalOffset -58.5 -> -61.5 -> -76.5; the row's CanvasGroup alpha ramps 0..1 in .05 s
  // and out over the last .08 s.
  static const float sa_a[4][2] = {{0.0f, 0.0f}, {0.05f, 1.0f}, {0.3667f, 1.0f}, {0.4467f, 0.0f}};
  static const float sa_x[2][2] = {{0.0f, 30.0f}, {0.08f, 0.0f}};
  static const float sa_y[4][2] = {{0.2794f, -58.5f}, {0.3454f, -61.5f}, {0.3667f, -61.5f}, {0.4467f, -76.5f}};
  GfxTexture* st = skin_get("game/lane/score_number.png");
  for (int ai = 0; ai < 16 && st; ++ai) {
    const double start = seat->score_adds[ai].start_ms;
    const int pts = seat->score_adds[ai].points;
    if (start <= -1e11 || pts <= 0) continue;
    const float t = (float)((g->real_ms - start) * 0.001);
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
                          DSY(l->at->additions + 5.5f + dy), DSW(56.0f), DSH(64.0f),
                          OTPV_RGBA(254, 102, 0, alpha));
    }
  }

  // Timing feedback over drum (player.rs: x=356, y=LANE_TOP-59, #379bff early / #ff4b41 late).
  if (g->real_ms - seat->timing_ms < 450.0) {
    // TimingFeedbackView.cs: the offset text lives .45 s and fades over its last .12 s; the
    // offset's sign is kept even when it rounds to zero (TimingOffsetText.Format, round away
    // from zero); the colour is EarlyColor < 0, LateColor > 0, white at 0.
    const float talpha = fminf(1.0f, (float)(0.45 - (g->real_ms - seat->timing_ms) * 0.001) / 0.12f);
    const double off = seat->last_offset_ms;
    const int mag = (int)(fabs(off) + 0.5);
    char tbuf[24];
    snprintf(tbuf, sizeof tbuf, "%s%dms", off < 0.0 ? "-" : "+", mag);
    const uint32_t col = off < 0.0 ? OTPV_RGB(55, 155, 255)
                       : off > 0.0 ? OTPV_RGB(255, 75, 65) : OTPV_RGB(255, 255, 255);
    sel_text_c(401.0f, l->at->timing, 38.0f,
               (col & 0x00FFFFFFu) | ((uint32_t)(talpha * 255.0f) << 24), 1, tbuf);
  }
}

static void draw_play_rank(const OtpvGame* g, const LaneShown* l) {
  const OtpvSeat* const seat = l->seat;
  // PlayScoreRankView.ShowScore: the score rank badge sits at (152,118) above the lane (208 px
  // ScoreRank prefab, anchor top-left of the NoteLane/ScoreCounter). On entering a new rank the
  // PlayScoreRank clip runs 2.6833 s: the badge drifts up 0..54.7 px over 2.6667 s, its alpha
  // rises over the first ~0.23 s and fades out by the end. The prefab's ScoreRankAnimation
  // shows the rank icon at its last frame, 5 px below the root's centre.
  if (!g->dan_mode && seat->play_rank >= 1 && seat->play_rank <= 7) {
    const float pt = (float)((g->real_ms - seat->play_rank_changed_ms) * 0.001);
    if (pt >= 0.0f && pt < 2.6834f) {
      const float pa = anim_step(otpv_play_rank_alpha, OTPV_PLAY_RANK_ALPHA_N, pt);
      const float py = anim_step(otpv_play_rank_y, OTPV_PLAY_RANK_Y_N, pt);
      char rp[64];
      snprintf(rp, sizeof rp, "game/rank_result_anim/s%d.png", 72 + 2 * seat->play_rank);
      const float side = 208.0f * anim_step(otpv_play_rank_scale, OTPV_PLAY_RANK_SCALE_N, pt);
      sel_tex(rp, 152.0f - side * 0.5f, l->at->rank - py - side * 0.5f, side, side,
              OTPV_RGBA(255, 255, 255, (uint32_t)(fminf(1.0f, fmaxf(0.0f, pa)) * 255.0f)));
    }
  }
}

static StageHeader stage_header(const OtpvGame* g, const OtpvSeat* seat) {
  return (StageHeader){.is_clear = seat->gauge >= (double)clear_cells(g, seat) * 200.0, .clear_alpha = seat->stage_clear_alpha, .shade = seat->stage_shade};
}

// TouchDrum; one that is disabled stays in sight, at rest. Unlike upstream, as the user asked, it goes as an ending
// begins, before the words come at 0.43 s.
#define DRUM_FADE_SEC 0.25f
static float drum_pad_alpha(const OtpvGame* g) {
  return g->ending_active ? fmaxf(0.0f, 1.0f - g->ending_t / DRUM_FADE_SEC) : 1.0f;
}
// With a second lane (GhostMode or a remote partner) the user asked, unlike upstream, for the drum to keep its full
// configured size and to be drawn last, over every layer of the play and its HUD. A play alone keeps it as the last of
// its HUD. What a finger strikes is the same size as before (DrumPad.Zone).
static void draw_drum_pad(const OtpvGame* g) {
  const float alpha = drum_pad_alpha(g);
  if (!drum_pad_shown(g) || alpha <= 0.0f) return;
  float scale[2];
  for (int i = 0; i < 2; ++i) {  // DrumSqueeze.anim
    const float t = drum_pad_enabled(g) ? (float)((g->real_ms - g->pad_at_ms[i]) / 70.0) : 2;
    scale[i] = t < 0 || t >= 2 ? 1.0f : 0.95f + 0.05f * fabsf(1.0f - t);
  }
  const int size = g->settings.drum_pad_size;
  settings_draw_drum_pad(g->settings.drum_pad_sides, size, scale[0], scale[1], alpha);
}

void render_play(const OtpvGame* g) {
  // Behind the shut curtain only once, for the pictures it has yet to load.
  if (g->intro_curtain && g->intro_curtain_t > -COVER_WAIT_SEC && curtain_covers(g->intro_curtain_t, 1)) {
    curtain_draw(g->intro_curtain_t, 1);
    return;
  }
  // The upper lane first, as each layer of the scene has them.
  LaneShown lanes[OTPV_SEATS];
  const int count = seat_count(g), first = g->second && g->second->own_below;
  const int two_lanes = g->second != NULL;
  for (int i = 0; i < count; ++i) show_lane(g, &g->seats[i ^ first], &lanes[i]);
  // Stage: OurTaikoPlay's own .otanim backdrop (header band crossfades to the clear clip).
  gfx_rect(0, 0, 960, 544, OTPV_RGB(165, 44, 36));  // Play's Backdrop: practice has it in sight under the lane
  // StageView.Show: Gauge = GaugePoints / (MaximumPoints * ClearThreshold) = Points / ClearPoints;
  // Clear = SoulGauge.IsClear (the same current-gauge test the header/scene crossfade uses).
  {
    const OtpvSeat* const seat = lanes[0].seat;
    const double clear_points = (double)clear_cells(g, seat) * 200.0;
    const int play_clear = seat->gauge >= clear_points;
    const StageView view = {.now = g->real_ms / 1000.0, .song = g->song_ms / 1000.0, .running = g->song_running,
                            .bpm = seat->cur_bpm, .gauge_ratio = seat->gauge / clear_points, .is_clear = play_clear, .gauge_full = seat->gauge >= 10000.0,
                            .clear_alpha = seat->stage_clear_alpha, .header_shade = seat->stage_shade,
                            .two = count == 2, .below = count == 2 ? stage_header(g, lanes[1].seat) : (StageHeader){0}};
    stage_draw(&view);
  }

  draw_play_title(g, lanes, count);
  // What lies in one layer of the scene is drawn for both before the next.
#define EACH_LANE for (const LaneShown* l = lanes; l < lanes + count; ++l)
  EACH_LANE draw_lane(g, l);
  EACH_LANE draw_soul_gauge(g, l->seat, l->at);  // PlayScene.SoulGaugeOrder: over the lane, under the notes
  if (g->dan_mode) dan_draw_gauge_border(g);
  EACH_LANE draw_lane_bars(l);
  EACH_LANE if (l->moves) draw_lane_notes(g, l);
  EACH_LANE if (l->moves) draw_lane_moji(g, l);
  EACH_LANE draw_lane_front(g, l);
  EACH_LANE {  // the last of the lane's foreground, under the HUD
    ending_ahead(g, l->seat);
    if (g->ending_active && !l->seat->no_ending) draw_ending(g, l->seat, l->at);
  }
  if (g->dan_mode) dan_draw_ending_text(g);
  // Don holding a balloon (DonLaneDriver.Stand): at the balloon spot, over the lane's foreground and under
  // the HUD, whose canvases follow in their order.
  draw_dons(g, lanes, count, 1);
  EACH_LANE draw_lane_hud(g, l);
  EACH_LANE {
    if (is_second(g, l->seat)) plate_draw_other(g->second->name, -44, l->at->plate, 1);
    else player_tag(g, -44, l->at->plate, 1);
  }
  // PlayScene.HeardTime: from the audio's start.
  lyrics_draw(g->lyrics, (g->song_ms + game_audio_offset_ms(g) * g->song_rate - g->seats[0].chart.offset_ms) / 1000.0);

  if (!two_lanes) draw_drum_pad(g);  // the last of the HUD, for a play alone

  // Over the HUD's canvas (100), each on its own: DrumrollCounter 105, ScoreAddition and TimingFeedback 110,
  // PlayScoreRank 120, Kusudama 130.
  EACH_LANE draw_roll_counter(l);
  EACH_LANE draw_score_adds(g, l);
  EACH_LANE draw_play_rank(g, l);
#undef EACH_LANE
  draw_kusudama(g);
  // GhostMode and a remote partner, as the user asked: the full-size drum is topmost over the play, its HUD and the
  // overlays above the HUD. The opening curtain, the pause menu and the FPS readout still come over it below.
  if (two_lanes) draw_drum_pad(g);

  // SongTransition opening half (frames 60..109, 532 ms) over the play scene.
#ifdef OTPV_ROOMS
  if (in_round(g)) room_play_draw(&g->round, &g->room, cards_from(g));
#endif
  if (g->second && g->second->draw) g->second->draw(g->second->of, g);
  if (g->intro_curtain) curtain_draw(g->intro_curtain_t, 1);

  draw_fps(g);

  // Pause overlay
  if (g->paused) pause_menu_draw(&g->pause);
  if (g->dan_mode && g->screen == OTPV_SCREEN_PLAY) dan_draw_cover(g);
}

// ---------------------------------------------------------------- Result
// Geometry from OurTaikoPlay's Result.Enso scene (Stage/ScorePage + FadeIn/Background), design px:
// Board (40,180) 903x847; Fuji (584,280) 1336x800;
// score digits 8 x 64x82 from x=392 down to 70 at y=322 (cells 0..9 outline, 10..19 fill);
// judge labels from max_combo_ja.png; judge_num cells 36x48 at x=842..718, rows y=290..538;
// crown (308,425) 168x168 with shine (232,349) 320x320; message (410,626) 520x340.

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

static void draw_ahead_of_time(const OtpvGame* g, OtpvScreen screen, int part);
static void render_loading(const OtpvGame* g) {
  // The closing half runs over song select; frame 55 stays while the song loads.
  if (!curtain_covers(g->loading_timer, 0)) {
    if (g->loading_over_play) render_play(g);
#ifdef OTPV_ROOMS
    else if (g->remote.on) remote_scene_draw(g);
    else if (over_room(g)) room_screen_draw(&g->room);
#endif
    else if (g->loading_over_ghost) ghost_select_draw(g);
    else render_select(g);
  } else if (g->loading_timer >= CURTAIN_SEC && g->loading_timer < CURTAIN_SEC + 0.25f) {
    work_at("what comes later");
    draw_ahead_of_time(g, g->screen, 0);
  }
  if (g->loading_over_ghost == 2) return;  // its pictures are still being read
  work_at("the curtain");
  curtain_draw(g->loading_timer, 0);
#ifdef OTPV_ROOMS
  remote_curtain_draw(g);
#endif
}

static float lumen_pop(const OtpvLumen* c, float land_ms, float now_ms) {
  const float f = c->first + (now_ms - land_ms) * 0.06f;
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
static void draw_rank_anim(const OtpvSeat* seat, float score_ox, float alpha) {
  const int rank = seat->res_rank;
  const ResultSeq* q = &seat->res_seq;
  if (rank < 1 || rank > 7 || q->rank_ms < 0 || q->now < q->rank_ms) return;
  const OtpvRankAnim* anim = &otpv_rank_anims[rank == 7 ? 1 : 0];
  int fi = q->skipped ? anim->nframes - 1 : (int)((q->now - q->rank_ms) * 0.06);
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
                    -row->rot, white_a(row->alpha * alpha),
                    row->blend == 8);
  }
}

// ---------------------------------------------------------------- Result (ResultBackground.cs, ResultBoard.cs)
// The sky, Mt Fuji, the clouds on their 720-frame loop and the header, the clear variant `clear` in. One picture under
// whatever the boards show. Upstream has the clear state's last layer on the first page of each board: it went with the
// page and with that board's own play, and cut the screen where the other had none.
//   Of one play that layer is footer_1p, a few sparkles. They are 6 px higher here, as the topmost is cut off flat
//   where its picture ends: that meets the header's line now.
//   Of two it is footer_2p, which hides Mt Fuji and the clouds below the header. It is the clear sky once more, to the
//   pixel, with the header's line. So here those are left out over the clear sky, and the clouds are not cut at that line.
static void draw_result_background(const OtpvGame* g, float clear, float alpha) {
  static const struct { int cloud; float y, scale; int mirror; const OtpvLumen *tx, *a; } CLOUDS[11] = {
      {0, 162.60f, 1.0f, 0, &otpv_cloud0_tx, &otpv_cloud0_a},
      {1, 905.25f, 1.0f, 0, &otpv_cloud1_tx, &otpv_cloud1_a},
      {1, 934.00f, 1.2f, 1, &otpv_cloud2_tx, &otpv_cloud2_a},
      {2, 622.00f, 1.0f, 0, &otpv_cloud3_tx, &otpv_cloud3_a},
      {3, 873.25f, 1.0f, 0, &otpv_cloud4_tx, &otpv_cloud4_a},
      {4, 873.25f, 1.0f, 0, &otpv_cloud5_tx, &otpv_cloud5_a},
      {5, 595.25f, 1.0f, 0, &otpv_cloud6_tx, &otpv_cloud6_a},
      {6, -17.70f, 1.0f, 0, &otpv_cloud7_tx, &otpv_cloud7_a},
      {2, 75.10f, 0.6f, 1, &otpv_cloud8_tx, &otpv_cloud8_a},
      {6, 214.30f, 1.0f, 0, &otpv_cloud9_tx, &otpv_cloud9_a},
      {7, 400.75f, 1.0f, 0, &otpv_cloud10_tx, &otpv_cloud10_a},
  };
  if (clear < 1.0f) {
    sel_flip("result/background/background_1p.png", 0, 0, 960, 1080, 0, white_a(alpha));
    sel_flip("result/background/background_1p.png", 960, 0, 960, 1080, 1, white_a(alpha));
  }
  if (clear > 0.0f) {
    sel_flip("result/background/bg_sky_clear.png", 960, 0, 960, 1080, 0, white_a(alpha * clear));
    sel_flip("result/background/bg_sky_clear.png", 0, 0, 960, 1080, 1, white_a(alpha * clear));
  }
  if (clear < 1.0f)  // Upstream's 583 leaves the screen's last column without it.
    sel_tex("result/background/bg_fuji.png", 584, 280, 1336, 800, white_a(alpha * (1 - clear)));
  const int plain = board_count(g) == 2;
  if (clear > 0.0f && !plain) {
    // one squash and stretch from when the clear state starts
    const float f = g->res_fuji_at < 0 ? 0.0f : (float)((g->res_ms - g->res_fuji_at) * 0.06);
    const float ty = lumen_sample(&otpv_fuji_ty, f, 280) - lumen_sample(&otpv_fuji_ty, 0, 280);
    const float sy = lumen_sample(&otpv_fuji_sy, f, 1) / lumen_sample(&otpv_fuji_sy, 0, 1);
    sel_tex("result/background/bg_fuji_clear.png", 584.65f, 280 + ty, 1336, 800 * sy, white_a(alpha * clear));
  }
  const float frame = (float)fmod(g->res_ms * 0.06, 720.0);
  for (int i = 0; i < 11; ++i) {
    const float x = lumen_sample(CLOUDS[i].tx, frame, 0), a = lumen_sample(CLOUDS[i].a, frame, 0) * alpha;
    for (int lit = 0; lit < 2 - plain; ++lit) {
      const float shown = a * (lit ? clear : 1.0f - clear);
      if (shown <= 0.004f) continue;
      char path[64];
      snprintf(path, sizeof path, "result/background/%s%d.png", lit ? "bg_cloud_clear_" : "bg_cloud_", CLOUDS[i].cloud);
      GfxTexture* t = skin_get(path);
      if (!t) continue;
      const float w = (float)gfx_texture_width(t) * 2.0f * CLOUDS[i].scale;  // stored at half size
      const float h = (float)gfx_texture_height(t) * 2.0f * CLOUDS[i].scale;
      sel_flip(path, CLOUDS[i].mirror ? x - w : x, CLOUDS[i].y, w, h, CLOUDS[i].mirror, white_a(shown));
    }
  }
  if (clear > 0.0f && !plain) sel_tex("result/background/footer_1p.png", 76, 170, 1796, 896, white_a(alpha * clear));
  sel_tex("result/background/bg_header.png", 0, 0, 1920, 176, white_a(alpha));
}

// A picture `scale` of its size about (cx, cy).
static void result_sprite(const char* rel, int cell, int cells, float cx, float cy, float w, float h,
                          float scale, float alpha) {
  if (alpha <= 0.002f) return;
  sel_uv(rel, (float)cell / (float)cells, 0, (float)(cell + 1) / (float)cells, 1, cx - w * scale * 0.5f,
         cy - h * scale * 0.5f, w * scale, h * scale, white_a(alpha));
}

// ResultBoard.DrawGauge, on the play lane's empty cells at 0.7.
static void draw_result_soul_gauge(const OtpvSeat* seat, int right, float ox, float alpha) {
  const ResultSeq* q = &seat->res_seq;
  // By the difficulty alone (ResultBoard's `art`), also where the play's gauge went by the level.
  const int id = seat->chart.course_id, art = id == 0 ? 0 : id >= 3 ? 2 : 1, clear_cell = 30 + 5 * art;
  const float scale = 0.7f, unit = 21.0f * scale, shift = (float)(clear_cell - 30) * 21.0f;
  const float gx = 74.0f + ox, gy = 209.0f, bar_x = 87.0f + ox;
  const uint32_t tint = white_a(alpha);
  if (q->now < RESULT_FADE_END_MS) return;

  GfxTexture* empty = skin_get(right ? "game/gauge/2p_unfilled.png" : "game/gauge/1p_unfilled.png");
  const float pieces[][3] = {
      {0.0f, 18.0f, 18.0f}, {20.0f, 24.0f, 597.0f + shift}, {26.0f, 55.0f, 29.0f},
      {57.0f, 61.0f, 418.0f - shift}, {63.0f, 65.0f, 2.0f}, {67.0f, 71.0f, 136.0f}};
  if (empty) {
    float x = gx;
    const float eh = (float)gfx_texture_height(empty);
    for (int i = 0; i < 6; ++i) {
      const float w = pieces[i][2] * scale;
      gfx_texture_draw_uv(empty, pieces[i][0], 0.0f, pieces[i][1] - pieces[i][0], eh, DSX(x), DSY(gy), DSW(w),
                          DSH(eh * scale), tint);
      x += w;
    }
  }

  const int shown = q->cells_shown, full = q->full && shown >= 50;
  const int lit = shown >= clear_cell - 1 && q->cleared;
  if (!full) {
    for (int cell = 0; cell < shown && cell < clear_cell - 1; ++cell)
      sel_tex(right ? "game/gauge/2p_bar.png" : "game/gauge/1p_bar.png", bar_x + (float)cell * unit, 240.0f, unit, 23.1f, tint);
    if (lit)
      sel_tex("game/gauge/bar_clear_transition.png", bar_x + (float)(clear_cell - 1) * unit, 215.0f, 16.8f, 50.4f, tint);
    for (int cell = clear_cell; q->cleared && cell < shown; ++cell) {
      sel_tex("game/gauge/bar_clear_top.png", bar_x + (float)cell * unit, 217.0f, unit, 23.8f, tint);
      sel_tex("game/gauge/bar_clear_bottom.png", bar_x + (float)cell * unit, 241.0f, unit, 22.4f, tint);
    }
  } else if (q->rainbow_ms >= 0) {
    // gauge_rainbow: each cel holds while the next fades in; two at most
    static const OtpvLumen* const CELS[9] = {&otpv_rainbow0_a, &otpv_rainbow1_a, &otpv_rainbow2_a,
                                             &otpv_rainbow3_a, &otpv_rainbow4_a, &otpv_rainbow5_a,
                                             &otpv_rainbow6_a, &otpv_rainbow7_a, &otpv_rainbow8_a};
    static const char* const SHEETS[3] = {"result/gauge/rainbow_easy.png", "result/gauge/rainbow_normal.png",
                                          "result/gauge/rainbow_hard.png"};
    const float f = (float)fmod((q->now - q->rainbow_ms) * 0.06, 40.0), fi = floorf(f);
    for (int i = 0, used = 0; i < 9 && used < 2; ++i) {
      if (fi < CELS[i]->first || fi > CELS[i]->last) continue;
      const float a = lumen_sample(CELS[i], f, 0);
      if (a <= 0) continue;
      cel_uv(SHEETS[art], 0.0f, 78.0f * (float)(i % 8), 1057.0f, 78.0f, 82.0f + ox, 212.0f, 739.9f, 54.6f,
              white_a(a * alpha));
      ++used;
    }
  }

  GfxTexture* tick = skin_get("game/gauge/tick.png");
  if (tick) {
    const float tw = (float)gfx_texture_width(tick), th = (float)gfx_texture_height(tick);
    for (int cell = 0; cell <= 50; ++cell) {
      const float top = (cell >= clear_cell) ? 0.0f : 33.0f;
      gfx_texture_draw_uv(tick, 0.0f, top, tw, th - top, DSX(gx + (12.0f + (float)cell * 21.0f) * scale),
                          DSY(gy + (12.0f + top) * scale), DSW(tw * scale), DSH((th - top) * scale),
                          white_a(0.68f * alpha));
    }
  }

  static const float CAPTION_X[3] = {518, 585, 663};
  sel_tex(lit ? "result/gauge/clear_ja.png" : "result/gauge/clear_dark_ja.png", CAPTION_X[art] + ox, 210, 84, 28, tint);
  float sheen = 0;
  if (lit && full && q->rainbow_ms >= 0) {
    // fever_fire: the flames, one cel at a time, and the sheen over the soul
    static const OtpvLumen* const FLAMES[8] = {&otpv_fire0_a, &otpv_fire1_a, &otpv_fire2_a, &otpv_fire3_a,
                                               &otpv_fire4_a, &otpv_fire5_a, &otpv_fire6_a, &otpv_fire7_a};
    float f = OTPV_FIRE_START + (float)((q->now - q->rainbow_ms) * 0.06);
    if (f >= OTPV_FIRE_LOOP) f = OTPV_FIRE_LOOP + fmodf(f - OTPV_FIRE_LOOP, OTPV_FIRE_END - OTPV_FIRE_LOOP);
    const float fi = floorf(f);
    for (int i = 0; i < 8; ++i) {
      if (fi < FLAMES[i]->first || fi > FLAMES[i]->last) continue;
      char path[64];
      snprintf(path, sizeof path, "result/gauge/tamashii_fire/%d.png", i);
      sel_tex(path, 794 + ox, 118, 179.2f, 179.2f, white_a(lumen_sample(FLAMES[i], f, 1) * alpha));
      if (fi < OTPV_FIRE_LOOP) sheen = lumen_sample(&otpv_fire_sheen_a, f, 0);
      else if ((int)(fi - OTPV_FIRE_LOOP) % 4 < 2)
        sheen = lumen_sample(&otpv_fire_sheen_a, (OTPV_FIRE_LOOP + OTPV_FIRE_END) * 0.5f, 0.5f);
      break;
    }
  }
  sel_tex(lit ? "game/gauge/tamashii.png" : "game/gauge/tamashii_dark.png", 823 + ox, 207, 61.6f, 61.6f, tint);
  if (sheen > 0.002f) sel_tex("game/gauge/tamashii_overlay.png", 823 + ox, 207, 61.6f, 61.6f, white_a(sheen * alpha));
}

// ResultBoard.DrawCrown: crown_mc from its start, then crown_loop's shine sweep.
static void draw_result_crown(const OtpvSeat* seat, float ox, float alpha) {
  static const char* const CROWNS[3] = {"result/crown/crown_clear.png", "result/crown/crown_fc.png",
                                        "result/crown/crown_dfc.png"};
  static const char* const SHINES[3] = {"result/crown/shine_clear.png", "result/crown/shine_fc.png",
                                        "result/crown/shine_dfc.png"};
  const ResultSeq* q = &seat->res_seq;
  if (!q->cleared || seat->res_crown < 1 || q->crown_ms < 0 || q->now < q->crown_ms) return;
  const float t = (float)((q->now - q->crown_ms) * 0.06), f = OTPV_CROWN_START + t;
  const float cx = 392 + ox, cy = 509;
  result_sprite(CROWNS[seat->res_crown - 1], 0, 1, cx, cy, 168, 168, lumen_sample(&otpv_crown_sx, f, 1),
                lumen_sample(&otpv_crown_a, f, 1) * alpha);
  if (t >= 13 && t <= 42)
    result_sprite("result/crown/crown_fade.png", 0, 1, cx, cy, 168, 168, lumen_sample(&otpv_cfx_sx, f, 1),
                  lumen_sample(&otpv_cfx_a, f, 0) * alpha);
  if (t >= 13 && t <= 49) {
    const float a = lumen_sample(&otpv_b1_a, f, 0) * alpha;
    gfx_set_blend(GFX_BLEND_ADD);
    result_sprite("result/crown/gleam.png", 3, 5, cx, cy, 320, 320, lumen_sample(&otpv_b1_sx, f, 0.1f), a);
    result_sprite("result/crown/gleam.png", 3, 5, cx, cy, 320, 320, lumen_sample(&otpv_b0_sx, f, 0.1f), a);
    gfx_set_blend(GFX_BLEND_ALPHA);
  }
  if (t >= 17 && t <= 119)
    result_sprite("result/crown/gleam.png", 4, 5, cx + lumen_sample(&otpv_st_tx, f, 30.2f),
                  cy + lumen_sample(&otpv_st_ty, f, -2.2f), 320, 320, lumen_sample(&otpv_st_sx, f, 0.5f),
                  lumen_sample(&otpv_st_a, f, 1) * alpha);
  if (f >= OTPV_CROWN_END - 5.0f) {
    const float span = (float)(OTPV_LOOP_LAST - OTPV_LOOP_FIRST + 1.0);
    const float k = floorf(fmodf(f - (OTPV_CROWN_END - 5.0f), span));
    for (int i = 0; i < 3; ++i)
      if (k >= otpv_loop_win[i][0] && k <= otpv_loop_win[i][1])
        result_sprite(SHINES[seat->res_crown - 1], i, 3, cx, cy, 320, 320, 1, alpha);
  }
}

// A number of `cells`-wide digits on a sheet, ones first at (cx, cy) and `pitch` apart to the left.
static void result_digits(const char* sheet, int first, int cells, int value, float cx, float cy, float w,
                          float h, float pitch, float scale, float alpha) {
  char b[16];
  const int n = snprintf(b, sizeof b, "%d", value < 0 ? 0 : value);
  for (int i = 0; i < n; ++i)
    result_sprite(sheet, first + b[n - 1 - i] - '0', cells, cx - (float)i * pitch, cy, w, h, scale, alpha);
}

#define RESULT_LINE_EM 1.277f  // PangWa SDF.asset: m_LineHeight 81.75 at m_PointSize 64
static const char* const RESULT_WORDS[4][2] = {{N_("再加把劲"), N_("咚!")}, {N_("好可惜咚")}, {N_("节奏很棒咚")}, {N_("做得好咚！")}};
static void draw_result_words(const OtpvSeat* seat, float cx, float s, float a, int moving) {
  const char* const* const text = RESULT_WORDS[result_message(seat)];
  const float line = text[1] ? 52 * RESULT_LINE_EM * s : 0;
  text_moving(moving);
  for (int i = 0; i < 2 && text[i]; ++i) sel_text_c(cx, 796 + ((float)i - 0.5f) * line, 52 * s, white_a(a), 1, tr(text[i]));
  text_moving(0);
}

// It pops up: draw_line's sizes of what grows, and its own.
static int result_words_ahead(const OtpvSeat* seat) {
  const char* const* const text = RESULT_WORDS[result_message(seat)];
  int there = 1;
  for (int i = 0; i < 2 && text[i]; ++i) {
    there &= text_ahead(26, 1, tr(text[i]));
    for (float px = 8; px < 40; px *= 1.189207f) there &= text_ahead(px, 1, tr(text[i]));
  }
  return there;
}

static void draw_result_score_page(const OtpvGame* g, const OtpvSeat* seat, float slide, float alpha) {
  const int right = on_right(g, seat);
  const float ox = slide + (right ? BOARD_APART : 0);
  const ResultSeq* q = &seat->res_seq;
  const float now = (float)q->now;
  const uint32_t tint = white_a(alpha);
  sel_tex(right ? "result/score/overlay/1.png" : "result/score/overlay/0.png", 40 + ox, 180, 903, 847, tint);
  sel_tex(right ? "result/bottom/chara_0/1.png" : "result/bottom/chara_0/0.png", 59 + ox, 606, 845, 355, tint);

  // BindOptions: the played options' badges on a plate as wide as their count
  const char* badges[4];
  int shown = 0;
  for (int row = 1; row <= 4; ++row) {
    const char* badge = option_badge_path(seat, row);
    if (badge) badges[shown++] = badge;
  }
  const float plate = right ? ox - 1 : ox;
  if (shown)
    result_sprite("result/score/mod_sanbai.png", shown - 1, 5, 382 + plate, 209, 268, 64, 1, alpha);
  const int course = seat->has_chart ? seat->chart.course_id : 3;
  result_sprite("result/score/difficulty.png", course < 0 ? 0 : course > 4 ? 4 : course, 5, 167 + ox, 204, 320, 96, 1, alpha);
  for (int i = 0; i < shown; ++i)
    result_sprite(badges[i], 0, 1, 299.5f + 43.0f * (float)i + plate, 209, 39, 38, 1, alpha);

  static const float LABELS[5][6] = {  // max_combo_ja.png's rects (y up) and where they stand
      {13, 250, 42, 49, 527, 288}, {13, 187, 43, 47, 527, 353}, {12, 124, 76, 47, 526, 416},
      {8, 63, 123, 47, 522, 477}, {10, 1, 204, 48, 524, 538}};
  const int values[5] = {seat->good, seat->ok, seat->bad, seat->rolls, seat->max_combo};
  for (int r = 0; r < 5; ++r) {
    const float* l = LABELS[r];
    dtex_uv("result/score/max_combo_ja.png", l[0], 300 - l[1] - l[3], l[2], l[3], l[4] + ox, l[5], l[2], l[3], tint);
  }
  for (int r = 0; r < 5 && r < q->rows_landed; ++r)
    result_digits("result/score/judge_num.png", 0, 10, values[r], 860 + ox, 314 + 62 * (float)r, 36, 48, 31,
                  lumen_pop(&otpv_judge_sx, (float)q->row_ms[r], now), alpha);
  sel_tex("result/score/score_shinuchi_ja.png", 74 + ox, 274, 420, 48, tint);
  if (q->now >= RESULT_FADE_END_MS && q->score_ms >= 0) {  // the outlines under the fills
    const float s = lumen_pop(&otpv_score_sx, (float)q->score_ms, now);
    result_digits("result/score/score_num.png", 0, 20, seat->score, 424 + ox, 363, 64, 82, 46, s, alpha);
    result_digits("result/score/score_num.png", 10, 20, seat->score, 424 + ox, 363, 64, 82, 46, s, alpha);
  }
  if (q->high_score_ms >= 0) {  // best_score: drops in, rebounds and settles
    const float f = OTPV_HS_START + (float)((q->now - q->high_score_ms) * 0.06);
    const float y = lumen_sample(&otpv_hs_ty, f, 0), a = lumen_sample(&otpv_hs_a, f, 1) * alpha;
    sel_tex("result/score/high_score.png", 64 + ox, 266 + y, 448, 64, white_a(a));
    text_moving(f < otpv_hs_ty.last);
    sel_text_fit(218.4f + ox, 292.6f + y, 24, 230, white_a(a), 1, tr("最高分更新！"));
    text_moving(0);
    result_digits("result/score/high_score_num.png", 0, 10, seat->res_high_diff, 457 + ox, 296 + y, 16, 20, 14, 1, a);
  }

  draw_rank_anim(seat, ox, alpha);
  draw_result_crown(seat, ox, alpha);
  if (q->message_done) {  // result_msg: half size to an overshoot, settled at 150 ms
    const float f = OTPV_MSG_START + (float)((q->now - q->message_ms) * 0.06);
    const float s = lumen_sample(&otpv_msg_sx, f, 1), a = lumen_sample(&otpv_msg_a, f, 1) * alpha;
    char path[64];
    snprintf(path, sizeof path, "result/crown/message/%d.png", result_message(seat) + (right ? 4 : 0));
    const float cx = (right ? 1249 : 670) + slide;
    result_sprite(path, 0, 1, cx, 796, 520, 340, s, a);
    draw_result_words(seat, cx, s, a, f < otpv_msg_sx.last ? 2 : 0);
  }
  draw_result_soul_gauge(seat, right, right ? 947 + slide : ox, alpha);
  const float tag = (right ? 1509 : 2) + slide;
  if (is_second(g, seat)) plate_draw_other(g->second->name, tag, 922, alpha);
  else player_tag(g, tag, 922, alpha);
  don_of(g, seat);
  don3d_draw_at(slide, alpha);
  don_done();
}

// Image, sliced: the shape with corners of 30, drawn at the radius asked for.
static void result_box(float cx, float cy, float w, float h, float radius, uint32_t color) {
  const float size = 64 * radius / 30;
  sel_nineslice("result/analysis_rounded.png", cx - w * 0.5f, cy - h * 0.5f, w, h, radius, size, size, color);
}

// TimingHistogramGraphic: the judgment windows, a column per 5 ms, the zero line and the mean.
// Returns the axis' top.
#define TIMING_BIN_MS 5.0
static int draw_timing_histogram(float x, float y, float w, float h, const float* offsets, int count, double mean,
                                 const double windows[3], double range, float alpha) {
  static const uint32_t BANDS[3] = {OTPV_RGB(255, 246, 188), OTPV_RGB(255, 236, 218), OTPV_RGB(211, 230, 246)};
  const float per_ms = w / (float)(2 * range), middle = x + w * 0.5f;
  gfx_rect(DSX(x), DSY(y), DSW(w), DSH(h), with_alpha(OTPV_RGB(232, 228, 222), alpha));
  for (int i = 2; i >= 0 && offsets; --i) {
    const float half = (float)windows[i] * per_ms;
    gfx_rect(DSX(middle - half), DSY(y), DSW(half * 2), DSH(h), with_alpha(BANDS[i], alpha));
  }
  int bins[128] = {0}, peak = 0, step = 1;
  const int n = (int)lround(2 * range / TIMING_BIN_MS);
  for (int i = 0; i < count; ++i) {
    int b = (int)floor((offsets[i] + range) / TIMING_BIN_MS);
    b = b < 0 ? 0 : b >= n ? n - 1 : b;
    if (++bins[b] > peak) peak = bins[b];
  }
  while (step * 4 < peak) {  // four steps of 1, 2, 5, 10, ...
    int power = 1;
    while (power * 10 <= step) power *= 10;
    step = step < 2 * power ? 2 * power : step < 5 * power ? 5 * power : 10 * power;
  }
  for (int i = 0; i <= 4; ++i)
    gfx_rect(DSX(x), DSY(y + h * (float)i / 4 - 1), DSW(w), 1, OTPV_RGBA(120, 112, 98, (uint32_t)(60 * alpha)));
  for (int i = 0; i < n; ++i) {
    if (!bins[i]) continue;
    const float left = x + (float)(i * TIMING_BIN_MS) * per_ms + 1, top = h * (float)bins[i] / (float)(step * 4);
    gfx_rect(DSX(left), DSY(y + h - top), DSW((float)TIMING_BIN_MS * per_ms - 2), DSH(top),
             with_alpha(OTPV_RGB(226, 83, 38), alpha));
  }
  gfx_rect(DSX(middle - 1), DSY(y), DSW(2), DSH(h), with_alpha(OTPV_RGB(55, 50, 45), alpha));
  if (count)
    for (float up = 0; up < h; up += 18) {
      const float len = fminf(10, h - up);
      gfx_rect(DSX(middle + (float)mean * per_ms - 2), DSY(y + h - up - len), DSW(4), DSH(len),
               with_alpha(OTPV_RGB(133, 38, 135), alpha));
    }
  return step * 4;
}

// TimingCalibration's two buttons and what there is to say about them.
static void draw_calibration(const OtpvGame* g, const OtpvSeat* seat, float ox, float alpha) {
  const TimingCalibration* c = &seat->calibration;
  static const char* const TITLES[2] = {N_("调整 A（音频偏移）"), N_("调整 B（判定偏移）")};
  const int done[2] = {c->audio_applied, c->judge_applied};
  char text[160], ms[24];
  for (int i = 0; i < 2; ++i) {
    const float cx = (i ? 692 : 272) + ox;
    const int can = calibration_can_apply(c, &g->settings, i), named = can && !is_second(g, seat);
    const float a = alpha * (can ? 1 : 0.45f);
    sel_vslice("song_select/box/bar_genre_back.png", cx - 192, 870, 384, 68, 22.4f, 140.8f, white_a(a));
    // The button is named only while it does something, and on the player's own board.
    if (named) hint_icon(i ? HINT_SQUARE : HINT_TRIANGLE, cx - 158, 904, alpha);
    const float middle = named ? cx + 18 : cx, room = named ? 300 : 372;
    sel_text_fit(middle, 891, 24, room, white_a(a), 1, tr(TITLES[i]));
    const int from = i ? c->played.judge_offset_ms : c->played.audio_offset_ms, to = calibration_recommended(c, i);
    snprintf(ms, sizeof ms, to ? "%+d ms" : "%d ms", to);
    if (done[i]) snprintf(text, sizeof text, tr("已调整 · %s"), ms);
    else snprintf(text, sizeof text, from ? "%+d ms → %s" : "%d ms → %s", from, ms);
    sel_text_fit(middle, 918, 23, room, white_a(a), 1, c->known ? text : "—");
  }
  const char* status = tr("每次修正平均偏差的 ½ · 每项限本局一次");
  if (seat->calibration_failed[0] || seat->calibration_failed[1]) status = tr("保存失败，请重试");
  else if (seat->auto_used) status = tr("自动演奏不提供偏移建议");
  else if (!c->known) status = tr("暂无有效击打，无法推荐");
  else if (!calibration_matches(c, &g->settings)) status = tr("偏移设置已变化，请重新游玩");
  else if (done[0] || done[1]) {
    snprintf(text, sizeof text, tr("已保存 %s，下次游玩生效"), done[0] && done[1] ? "A / B" : done[0] ? "A" : "B");
    status = text;
  } else if (!c->correction_ms) status = tr("平均偏差不足 1 ms，无需调整");
  sel_text_fit(482 + ox, 952, 20, 824, with_alpha(OTPV_RGB(44, 37, 31), alpha), 0, status);
}

// ResultAnalysisView's details page.
static void draw_result_timing_page(const OtpvGame* g, const OtpvSeat* seat, float slide, float alpha) {
  const float ox = slide + (on_right(g, seat) ? BOARD_APART : 0);
  const uint32_t ink = with_alpha(OTPV_RGB(44, 37, 31), alpha), cream = with_alpha(OTPV_RGB(255, 250, 232), alpha);
  const int n = seat->auto_used ? 0 : seat->hit_offset_count;
  double mean = 0, m2 = 0, absolute = 0, windows[3];
  int early = 0, late = 0, missed = 0;
  for (int i = 0; i < n; ++i) {
    const double v = seat->hit_offsets[i], delta = v - mean;
    mean += delta / (i + 1);
    m2 += delta * (v - mean);
    absolute += fabs(v);
    early += v < 0;
    late += v > 0;
  }
  if (!seat->auto_used && seat->has_chart)
    for (int i = 0; i < seat->chart.note_count; ++i)
      missed += seat->chart.notes[i].missed && seat->chart.notes[i].kind != OTPV_NOTE_MINE;
  play_windows(g, seat, &windows[0], &windows[1], &windows[2]);
  const double half = TIMING_BIN_MS / 2;
  const double range = fmax(132.5, half + (floor((windows[2] - half) / TIMING_BIN_MS) + 1) * TIMING_BIN_MS);

  result_box(482 + ox, 590, 884, 776, 30, ink);
  result_box(482 + ox, 590, 866, 758, 30 / 1.4736842f, cream);
  result_box(482 + ox, 255, 848, 70, 30 / 2.8f, with_alpha(OTPV_RGB(235, 77, 31), alpha));
  sel_text_c(482 + ox, 255, 42, white_a(alpha), 1, tr("判定详情"));

  static const char* const CAPTIONS[3] = {N_("平均偏差"), N_("标准差"), N_("平均绝对偏差")};
  char value[3][32] = {"—", "—", "—"}, text[128];
  if (n) {
    snprintf(value[0], sizeof value[0], fabs(mean) < 0.05 ? "0.0 ms" : "%+.1f ms", mean);
    if (n > 1) snprintf(value[1], sizeof value[1], "%.1f ms", sqrt(fmax(0, m2 / n)));
    snprintf(value[2], sizeof value[2], "%.1f ms", absolute / n);
  }
  for (int i = 0; i < 3; ++i) {
    sel_text_fit(204 + 278 * (float)i + ox, 330, 28, 270, ink, 0, tr(CAPTIONS[i]));
    sel_text_c(204 + 278 * (float)i + ox, 379, 40, ink, 0, value[i]);
  }

  const int top = draw_timing_histogram(135 + ox, 460, 744, 248, seat->auto_used ? NULL : seat->hit_offsets, n, mean,
                                        windows, range, alpha);
  sel_text_c(112 + ox, 432, 24, ink, 0, tr("次数"));
  for (int i = 0; i <= 4; ++i) {
    snprintf(text, sizeof text, "%d", top * i / 4);
    sel_text_c(98 + ox, 708 - 62 * (float)i, 24, ink, 0, text);
  }
  for (int i = -2; i <= 2; ++i) {
    snprintf(text, sizeof text, i ? "%+d" : "%d", i * 50);
    sel_text_c(507 + (float)(i * 50 * 372 / range) + ox, 732, 24, ink, 0, text);
  }
  sel_text_fit(507 + ox, 774, 25, 744, ink, 0, tr("早 ← 偏差 ms → 晚    每格 5 ms"));
  {
    static const struct { const char* s; uint32_t color; } RUNS[6] = {
        {N_("底色："), OTPV_RGB(44, 37, 31)}, {N_("良"), OTPV_RGB(0x9A, 0x77, 0x00)}, {" / ", OTPV_RGB(44, 37, 31)},
        {N_("可"), OTPV_RGB(0xB4, 0x53, 0x29)}, {" / ", OTPV_RGB(44, 37, 31)}, {N_("不可"), OTPV_RGB(0x39, 0x75, 0xA0)}};
    float widths[6], all = 0, size = 23;
    for (int i = 0; i < 6; ++i) all += widths[i] = sel_text_width(size, tr(RUNS[i].s));
    const float fit = all > 290 ? 290 / all : 1;  // between the axis' name and the other legend
    float x = 317 + ox - all * fit * 0.5f;
    size *= fit;
    for (int i = 0; i < 6; ++i) {
      widths[i] *= fit;
      sel_text_c(x + widths[i] * 0.5f, 432, size, with_alpha(RUNS[i].color, alpha), 0, tr(RUNS[i].s));
      x += widths[i];
    }
  }
  const char* legend = !n ? tr("虚线：平均偏差") : mean < 0 ? tr("虚线：平均偏差 · 偏早") : mean > 0 ? tr("虚线：平均偏差 · 偏晚") : tr("虚线：平均偏差 · 居中");
  sel_text_fit(676 + ox, 432, 23, 368, with_alpha(OTPV_RGB(133, 38, 135), alpha), 0, legend);
  snprintf(text, sizeof text, seat->played.judge_custom ? tr("有效击打 %d    漏打 %d    自定义判定 不计成绩") : tr("有效击打 %d    漏打 %d"), n, missed);
  sel_text_fit(482 + ox, 815, 28, 824, ink, 0, text);
  if (n > early + late) snprintf(text, sizeof text, tr("早 %d    晚 %d    零偏差 %d"), early, late, n - early - late);
  else snprintf(text, sizeof text, tr("早 %d    晚 %d"), early, late);
  sel_text_fit(482 + ox, 850, 28, 824, ink, 0, text);
  if (!n)
    sel_text_c(507 + ox, 584, 32, ink, 0, seat->auto_used ? tr("自动演奏不统计手动偏差") : tr("暂无有效击打"));
  draw_calibration(g, seat, ox, alpha);
}

// ResultNavigation: a board's page switch.
static void draw_result_pager(const OtpvSeat* seat, float ease, float cx, float cy) {
  const uint32_t ink = OTPV_RGB(44, 37, 31);
  const float marker = cx - 73 + 146 * (seat->res_page ? ease : 1 - ease);
  result_box(cx, cy + 4, 380, 56, 28, OTPV_RGBA(0, 0, 0, 77));
  result_box(cx, cy, 380, 56, 28, ink);
  result_box(cx, cy, 372, 48, 24, OTPV_RGB(255, 250, 232));
  result_box(marker, cy, 140, 40, 20, OTPV_RGB(238, 82, 39));
  hint_icon(HINT_LEFT_SMALL, cx - 164, cy, 1);
  hint_icon(HINT_RIGHT_SMALL, cx + 164, cy, 1);
  sel_text_fit(cx - 73, cy, 24, 128, seat->res_page ? ink : WHITE, 0, tr("成绩"));
  sel_text_fit(cx + 73, cy, 24, 128, seat->res_page ? WHITE : ink, 0, tr("判定详情"));
}

// In words what upstream's button did, which a tap anywhere does here (tap): between the switches of two boards.
static float result_way(const OtpvGame* g, int ended, const char** text) {
  const float size = 30;
  *text = !ended ? tr("/ 点击屏幕  跳过演出") : has_leave(g) ? tr("/ 点击屏幕  返回房间") : tr("/ 点击屏幕  返回选曲");
  return board_count(g) == 2 ? fminf(size, size * (430 - hint_icon_width(HINT_CIRCLE)) / sel_text_width(size, *text)) : size;
}
static void draw_result_way(const OtpvGame* g) {
  const char* text;
  const float size = result_way(g, reveal_ended(g), &text);
  hint_text(HINT_CIRCLE, board_count(g) == 2 ? 981 : 984, 1028, size, WHITE, 1, text);
}

static void render_result(const OtpvGame* g) {
#ifdef OTPV_ROOMS
  if (remote_result_up(g)) {
    remote_result_show(g);
    draw_fps(g);
    if (g->rating.open) rating_draw(&g->rating);
    return;
  }
#endif
  // The sky clears with whichever board cleared first.
  float clear = 0;
  for (int b = 0; b < board_count(g); ++b) clear = fmaxf(clear, result_clear(g, &g->seats[b]));
  // FadeIn: a copy of the backdrop over everything, gone 100 + 316.67 ms into the reveal
  const float cover = g->res_reveal_at < 0 ? 1.0f
      : 1.0f - (float)fmax(0, fmin(1, (g->seats[0].res_seq.now - RESULT_FADE_DELAY_MS) / RESULT_FADE_MS));
  // Under the shut cover, for its letters: made as the page turns, they would cost the turn its frames.
  for (int b = 0; b < board_count(g) && g->cover == 2 && g->cover_t < 0; ++b) draw_result_timing_page(g, &g->seats[b], 0, 1);
  draw_result_background(g, clear, 1);
  // Nor do the title and the names wait for the fade.
  if (cover >= 1.0f && !(g->cover == 2 && g->cover_t < 0)) return;
  if (song_played(g)) sel_text_fit(960, 82, 56, 1730, WHITE, 1, song_played(g)->title);

  for (int b = 0; b < board_count(g); ++b) {
    // ResultAnalysisView.DrawPages: CubicOut over 0.16 s and 65 px
    const OtpvSeat* const seat = &g->seats[board_seat(g, b)];
    const float left = 1.0f - fminf(1.0f, fmaxf(0.0f, seat->res_page_t)), ease = 1.0f - left * left * left;
    const float in = (float)seat->res_page_dir * (1 - ease) * 65, out = -(float)seat->res_page_dir * ease * 65;
    if (!seat->res_page || ease < 1) draw_result_score_page(g, seat, seat->res_page ? out : in, seat->res_page ? 1 - ease : ease);
    if (seat->res_page || ease < 1) draw_result_timing_page(g, seat, seat->res_page ? in : out, seat->res_page ? ease : 1 - ease);
    draw_result_pager(seat, ease, (float)PAGER_X[b], (float)PAGER_Y[b]);
  }
  draw_result_way(g);
  if (cover > 0) draw_result_background(g, clear, cover);
  draw_fps(g);
  if (g->rating.open) rating_draw(&g->rating);
}

int own_result_ahead(const OtpvGame* g) {
  const OtpvSeat* const seat = &g->seats[0];
  int there = fit_ahead(56, 1730, 1, song_played(g) ? song_played(g)->title : "") & fit_ahead(24, 128, 0, tr("成绩")) & fit_ahead(24, 128, 0, tr("判定详情"));
  there &= fit_ahead(30, 1920, 1, tr("/ 点击屏幕  跳过演出")) & fit_ahead(30, 1920, 1, tr("/ 点击屏幕  返回房间")) & fit_ahead(24, 230, 1, tr("最高分更新！"));
  return there & result_words_ahead(seat);
}

// The characters of what comes up at the press of a button. Under the shut cover or curtain, where nobody
// sees them made: a panel's take tens of milliseconds, which its fade would lose.
#define AHEAD_PARTS (ENTRY_AHEAD_PARTS - 1)  // Entry's without itself; the others have one
static void draw_ahead_of_time(const OtpvGame* g, OtpvScreen screen, int part) {
  text_only_asked(1);
  if (screen == OTPV_SCREEN_ENTRY && part == 0) {
    static LoginPanel login;
    login_open(&login);
    login.shown_sec = 1;
    for (int i = 0; i < LOGIN_ACCOUNTS + login.account_count; ++i) {
      login.cursor = i;
      login.turned = (float)i;
      login.stage = i == LOGIN_NEW ? LOGIN_WAITING : LOGIN_CHOOSE;  // what else it has there, it has with any
      login_draw(&login);
    }
  } else if (screen == OTPV_SCREEN_ENTRY && part == 1) {
    static SettingsOverlay settings;
    OtpvSettings now = g->settings;
    settings_overlay_open(&settings, &now);
    for (settings.fade_sec = 0.05f; settings.fade_sec < 2; settings.fade_sec += 1) settings_overlay_draw(&settings, &now);
  } else if (screen == OTPV_SCREEN_ENTRY && part == 2) {
    static PageCard card;
    for (int about = ABOUT_FEEDBACK; about <= ABOUT_GITHUB; ++about) {
      page_card_open(&card, (AboutPart)about);
      card.fade_sec = 1;
      page_card_draw(&card);
    }
    hint_ahead(tr("选择"));  // hints_entry
    hint_ahead(tr("确定"));
    hint_ahead(tr("返回"));
  } else if (screen == OTPV_SCREEN_ENTRY) {
    draw_entry_credit(1, 5, 0);  // it fades in
    for (int focus = 0; focus < g->entry_board_count; ++focus)
      for (int i = 0; i < g->entry_board_count; ++i)
        for (int moving = 1; moving >= 0; --moving) {
          float at[2];
          entry_slot(i - focus, at);
          text_moving(moving);
          entry_board_text(g->entry_boards[i], at, i == focus, i == focus, 1);
        }
#ifdef OTPV_ROOMS
  } else if (screen == OTPV_SCREEN_ROOM) {
    if (part < ROOM_AHEAD_PARTS) room_screen_draw_ahead(&g->room, part);
  } else if (screen == OTPV_SCREEN_REMOTE) {
    if (part < REMOTE_AHEAD_PARTS) remote_screen_draw_ahead(part);
  } else if (screen == OTPV_SCREEN_RESULT && part && remote_result_up(g)) {
    if (part == 1) remote_result_draw_ahead();
  } else if (screen == OTPV_SCREEN_SELECT && part && g->room_select.on) {
    room_select_draw_ahead(part);
#endif
  } else if (screen == OTPV_SCREEN_RESULT && part == 3) {
    const char* text;
    const float size = result_way(g, 1, &text);
    text_ahead(size * 0.5f, 1, text);
#ifdef OTPV_ROOMS
    if (in_round(g)) round_result_ahead(g);
#endif
  } else if (screen == OTPV_SCREEN_RESULT && part) {
    for (int b = 0; b < board_count(g); ++b) {
      const OtpvSeat* const seat = &g->seats[b];
      const int right = on_right(g, seat);
      if (part == 1) {  // in every size the balloon has as it pops up, and the record as it drops in
        for (float f = otpv_msg_sx.first; f < otpv_msg_sx.last; f += 0.25f)
          draw_result_words(seat, right ? 1249 : 670, lumen_sample(&otpv_msg_sx, f, 1), 1, 2);
        for (int moving = 1; moving >= 0; --moving) {
          draw_result_words(seat, right ? 1249 : 670, 1, 1, moving);
          text_moving(moving);
          sel_text_fit(218.4f + (right ? BOARD_APART : 0), 292.6f + lumen_sample(&otpv_hs_ty, otpv_hs_ty.last, 0), 24, 230, WHITE, 1, tr("最高分更新！"));
        }
      } else if (part == 2) {  // on its way in, too
        text_moving(1);
        draw_result_timing_page(g, seat, 0, 1);
        text_moving(0);
      }
    }
  } else if (part) {
  } else if (screen == OTPV_SCREEN_RESULT && g->rating_due) {
    static RatingPrompt rating;
    rating_open(&rating, song_played(g)->title);
    rating_draw(&rating);
  } else if (screen == OTPV_SCREEN_SELECT && g->song_count) {
    text_moving(1);  // these move as soon as the cover is open
    for (int i = 0; i < g->wheel.count && i < 24; ++i) {
      const WheelBoard* b = &g->wheel.boards[i];
      if (b->kind == WHEEL_FOLDER) sel_text_fit(960, 540, 42, 860, WHITE, 1, g->wheel.folders[b->folder].title);
    }
    text_moving(0);
    static SearchPanel search;
    search_panel_open(&search, &g->query);
    search.shown_sec = 1;
    search_panel_draw(&search);
    draw_option_panel(g, &g->seats[0]);
    best_score_ahead();
    hints_ahead();
    for (int i = 0; i < 2; ++i) fit_ahead(29, 211.6f, 1, tr(URA_NAMES[i]));
    char path[64];
    const int genre = wheel_focus(&g->wheel)->genre;
    snprintf(path, sizeof path, "song_select/box/box_chara/%d.png", genre < 9 ? genre : 9);
    skin_get(path);
    skin_get("song_select/box/song_count_balloon.png");
    skin_get("game/judge_counter/panel.png");
    skin_get("game/judge_counter/bar.png");
    skin_get("game/lane/score_number.png");
#ifdef OTPV_ROOMS
  } else if (screen == OTPV_SCREEN_LOADING && in_round(g)) {
    room_play_draw_ahead(&g->round);
#endif
  } else if (screen == OTPV_SCREEN_LOADING && g->second && g->second->draw_ahead) {
    g->second->draw_ahead(g->second->of);
  } else if (screen == OTPV_SCREEN_LOADING) {
    static PauseMenu menu;
    menu = g->pause;
    menu.practice = g->practice_mode;
    menu.song = song_played(g)->title;
    pause_menu_open(&menu);
    menu.alpha = 1;
    for (int i = 1; i <= 2; ++i) {
      menu.slide = 0.5f * (float)i;
      pause_menu_draw(&menu);
    }
  }
  if (screen == OTPV_SCREEN_LOADING && song_played(g)) {
    const float room = play_title_room(g);
    fit_ahead(PLAY_TITLE, room, 1, song_played(g)->title);
    fit_ahead(PLAY_SUBTITLE, room, 1, play_subtitle(g, song_played(g)));
    text_ahead(38 * 0.5f, 1, "0123456789+-ms");  // TimingFeedbackView's
  }
  text_only_asked(0);
}

void draw_entry_ahead(const OtpvGame* g, int part) {
  if (part < AHEAD_PARTS) draw_ahead_of_time(g, OTPV_SCREEN_ENTRY, part);
  text_only_asked(1);
  if (part == AHEAD_PARTS) render_entry(g);
  text_only_asked(0);
}

void game_count_frame(OtpvGame* g, float sec) {
  ++g->fps_frames;
  if ((g->fps_sec += sec) < 0.5f) return;
  g->fps = (int)((float)g->fps_frames / g->fps_sec + 0.5f);
  g->fps_frames = 0;
  g->fps_sec = 0;
}

// FpsCounter, FpsPanel: 222x45 in the corner of every scene but the curtain's.
static void draw_fps(const OtpvGame* g) {
  if (!g->settings.fps_counter || g->screen == OTPV_SCREEN_LOADING || g->screen == OTPV_SCREEN_DAN_LOADING) return;
  const int play = g->screen == OTPV_SCREEN_PLAY, strip = g->screen == OTPV_SCREEN_ENTRY || g->screen == OTPV_SCREEN_SELECT;
  const float x = play ? 100 : 1662, y = play ? 2 : strip ? 1028 : 1011;  // in the middle of hints_bar's
  char text[16];
  text_ahead(13.5f, 1, "0123456789");
  if (g->fps < 0) snprintf(text, sizeof text, "FPS --");
  else snprintf(text, sizeof text, "FPS %d", g->fps);
  gfx_rect(DSX(x), DSY(y), DSW(222), DSH(45), OTPV_RGBA(28, 29, 32, 225));
  text_draw(DSX(x + 12), DSY(y + 22.5f), 13.5f, WHITE, 1, text);
}

void game_prepare(const OtpvGame* g) {
  don3d_show(g->settings.chara_3d);
  if (g->don_scene != OTPV_DON_NONE || g->second) don3d_prepare();
}

int game_unseen(const OtpvGame* g) { return (g->cover == 2 && g->cover_t < 0) || (g->intro_curtain && g->intro_curtain_t < 0); }
// Or before a shut curtain that nothing moves on.
int game_still(const OtpvGame* g) { return game_unseen(g) || (g->screen == OTPV_SCREEN_LOADING && !g->cover && g->loading_timer >= CURTAIN_SEC); }

void game_render(const OtpvGame* g) {
  if (!g->login.open && !g->search.open) gfx_glass_release();
  // Where nothing is seen yet a frame may take longer.
  text_hurry(game_unseen(g) ? 7000 : 4000);
  work_at("the screen");
  switch (g->screen) {
    case OTPV_SCREEN_ENTRY:   render_entry(g);   break;
    case OTPV_SCREEN_SELECT:  render_select(g);  break;
    case OTPV_SCREEN_LOADING: render_loading(g); break;
    case OTPV_SCREEN_PLAY:    render_play(g);    break;
    case OTPV_SCREEN_RESULT:  render_result(g);  break;
    case OTPV_SCREEN_DAN_SELECT:  dan_draw_select(g);  break;
    case OTPV_SCREEN_DAN_LOADING: dan_draw_loading(g); break;
    case OTPV_SCREEN_DAN_RESULT:  dan_draw_result(g);  break;
    case OTPV_SCREEN_TITLE:   title_draw(g);     break;
    case OTPV_SCREEN_GHOST_SELECT: ghost_select_draw(g); break;
#ifdef OTPV_ROOMS
    case OTPV_SCREEN_ROOM:
    case OTPV_SCREEN_REMOTE:  render_room(g);    break;
#endif
    default: break;
  }
#ifdef OTPV_ROOMS
  if (in_round(g) && g->screen != OTPV_SCREEN_ROOM && g->screen != OTPV_SCREEN_SELECT) draw_over_round(g);
  remote_scene_lines(g);
#endif
  work_at("what comes later");
  if (g->cover == 2 && g->cover_t < 0)  // after what is seen first, over the three frames there are at least
    for (int part = g->hidden_frames; part < AHEAD_PARTS; ++part) {
      draw_ahead_of_time(g, g->screen, part);
      if (part < 2) break;
    }
  work_at("the cover");
  if (g->screen == OTPV_SCREEN_DAN_SELECT || g->screen == OTPV_SCREEN_DAN_RESULT || g->screen == OTPV_SCREEN_GHOST_SELECT) draw_fps(g);
  if (g->screen != OTPV_SCREEN_ENTRY) friends_draw();  // there they are under the settings
  if (g->cover) {
    const float p = fmaxf(0.0f, fminf(1.0f, g->cover_t / (g->cover == 1 ? COVER_CLOSE_SEC : COVER_OPEN_SEC)));
    const float left = powf(1.0f - p, 5.0f);  // OutQuint
    gfx_rect(0, 0, 960, 544, with_alpha(OTPV_RGB(28, 29, 32), g->cover == 1 ? 1.0f - left : left));
  }
}
