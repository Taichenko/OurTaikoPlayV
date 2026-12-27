// The play on the second lane (second_seat.h), by the game's own frames: that the player's is what it is alone, that
// theirs is what was struck there, and what the two share.
//   (objects of the game) second_seat_test <empty folder>
// Upstream: GhostMode.cs, RemoteMode.cs, Kusudama.cs, PlayerLane.cs, and Tests' KusudamaFlowTests.cs, DoublePlayFlowTests.cs.
static int s_judged[2], s_renda[2];  // what the stage was told of each lane
static void show_judged(int below, int missed, double bpm) { (void)missed; (void)bpm; ++s_judged[below]; }
static void show_renda(int below) { ++s_renda[below]; }
#define stage_judged show_judged
#define stage_renda_hit show_renda
#include "play_test.h"

#include "../src/second_demo.h"

static OtpvSeat* const p2 = &g.seats[1];
#define FRAME (1.0f / 60)

static int s_sounds[256];  // by OtpvActionType
static int listen(void* u, OtpvActionType a, const char* o, double f, OtpvSongEntry* s, int c, int sc, int cr, int r) {
  (void)u; (void)o; (void)f; (void)s; (void)c; (void)sc; (void)cr; (void)r;
  if ((int)a >= 0 && (int)a < 256) ++s_sounds[a];
  return 0;
}

static void write_song(const char* text) {
  char path[600];
  snprintf(path, sizeof path, "%s/two.tja", s_dir);
  FILE* f = fopen(path, "wb");
  if (!f) { printf("cannot write %s\n", path); exit(2); }
  fputs(text, f);
  fclose(f);
  game_fini(&g);
  game_init(&g, s_dir, NULL, NULL, (OtpvCallbacks){listen, NULL});
  g.sel_song = 0;
  p1->sel_course = course_index(&g.songs[0], 3);
  p1->auto_play = 0;
  p1->opt_speed = 15;
  memset(s_sounds, 0, sizeof s_sounds);
  s_judged[0] = s_judged[1] = s_renda[0] = s_renda[1] = 0;
}

// The player: every note on the frame that reaches it but each `leaves`th, and a roll every fourth frame.
static int s_leaves;
static void strike_own(int frame) {
  const double to = g.song_ms + FRAME * 1000;
  if (!g.song_running || g.ending_active || g.paused) return;
  for (int i = 0; i < p1->chart.note_count; ++i) {
    const OtpvNote* n = &p1->chart.notes[i];
    if (n->state || !branch_active(&p1->chart, n->branch, n->route)) continue;
    if (note_is_long(n) ? to < n->time_ms || to >= n->end_ms || frame % 4 : to < n->time_ms || (s_leaves && i % s_leaves == 0)) continue;
    const int ka = n->kind == OTPV_NOTE_KA || n->kind == OTPV_NOTE_BIG_KA;
    p1->pad_faces = 1 << (ka ? KEY_LEFT_KA : KEY_LEFT_DON) | STRUCK_FIRST(ka ? KEY_LEFT_KA : KEY_LEFT_DON);
    return;
  }
}

static int s_frame;
static void frame(void) {
  strike_own(s_frame++);
  game_update(&g, FRAME, 0, 0, 0);
}
static void open_play(void) {
  s_frame = 0;
  begin();
  for (int i = 0; i < 600 && !g.song_running; ++i) game_update(&g, FRAME, 0, 0, 0);
}

// All a seat was, frame by frame, without what tells one copy in memory from another.
static uint64_t trace(uint64_t was, const OtpvSeat* seat) {
  static OtpvSeat now;
  memcpy(&now, seat, sizeof now);
  memset(&now.chart, 0, sizeof now.chart);
  now.inputs = NULL;
  for (size_t at = 0; at + 4 <= sizeof now; at += 4) {
    uint32_t word;
    memcpy(&word, (const char*)&now + at, 4);
    was = (was ^ word) * 1099511628211u;
  }
  return was;
}
static uint64_t s_notes;
static uint64_t play_to_ending(void) {
  uint64_t seen = 0;
  while (!g.ending_active && g.song_ms < 60000) {
    frame();
    if (g.song_ms < p1->chart.duration_ms + 1900) seen = trace(seen, p1);
  }
  s_notes = 0;
  for (int i = 0; i < p1->chart.note_count; ++i)
    s_notes = (s_notes ^ (uint64_t)(p1->chart.notes[i].state + 8 * p1->chart.notes[i].roll_hits)) * 1099511628211u;
  return seen;
}

// ---------------------------------------------------------------- the player's own play

#define ONI \
  "TITLE:Two\nBPM:120\nOFFSET:-0.5\nCOURSE:Oni\nLEVEL:9\nBALLOON:6\n#START\n1212112211221122,\n3000400030004000,\n60000000,\n00000008,\n" \
  "70000000,\n00800000,\n#GOGOSTART\n1212112211221122,\n#GOGOEND\n#SECTION\n1111,\n#BRANCHSTART p,60,90\n#N\n1010,\n#E\n11101110,\n" \
  "#M\n1122112211221122,\n#BRANCHEND\n#END\n"
#define EASY \
  "COURSE:Easy\nLEVEL:3\nBALLOON:4\n#START\n1010,\n2020,\n50000000,\n00000008,\n70000000,\n00800000,\n1110,\n1020,\n#SECTION\n1111,\n" \
  "#BRANCHSTART p,60,99\n#N\n1010,\n#E\n1110,\n#M\n1111,\n#BRANCHEND\n1212,\n,\n1111,\n1111,\n1111,\n#END\n"

typedef struct { int counts[7], judged, ending; double end_ms; float lasts; } Theirs;
static Theirs theirs(void) {
  return (Theirs){{p2->good, p2->ok, p2->bad, p2->rolls, p2->score, p2->max_combo, p2->branch.current}, s_judged[1], !p2->no_ending, g.song_ms, g.ending_duration};
}

static void beside(void) {
  printf("the player's play beside another\n");
  write_song(ONI EASY);
  open_play();
  const uint64_t alone = play_to_ending(), notes = s_notes;
  const double alone_end = g.song_ms;
  const int own[4] = {p1->good, p1->bad, p1->rolls, p1->score}, judged = s_judged[0];
  static int sounds[256];
  memcpy(sounds, s_sounds, sizeof sounds);
  want("alone it is played", p1->good > 20 && p1->rolls > 5, 1);
  Theirs seen[2];
  for (int kind = SECOND_GHOST; kind <= SECOND_REMOTE; ++kind) {
    for (int below = 0; below < 2; ++below) {
      printf(" %s, the player %s\n", kind == SECOND_GHOST ? "a ghost" : "a partner", below ? "below" : "above");
      write_song(ONI EASY);
      second_demo(&g, kind, below, course_index(&g.songs[0], 0));
      open_play();
      want("they have their chart", p2->has_chart && p2->chart.course_id == 0 && p1->chart.course_id == 3, 1);
      const uint64_t with = play_to_ending();
      want("every frame of the player's seat", with == alone, 1);
      want("every note", s_notes == notes, 1);
      want("the counts", own[0] == p1->good && own[1] == p1->bad && own[2] == p1->rolls && own[3] == p1->score, 1);
      want("the stage hears of each lane where it is", s_judged[below] == judged && s_judged[!below] > 0 && s_renda[!below] > 0, 1);
      want("the song ends with the longer chart", g.song_ms > alone_end + 3000 && g.song_ms - ending_at_ms(&g, p2) < 20, 1);
      want("both have an ending", !p2->no_ending && g.ending_duration >= 3, 1);
      if (kind == SECOND_REMOTE) {
        s_sounds[OTPV_ACT_SFX_TICK] = sounds[OTPV_ACT_SFX_TICK];  // the longer song's
        s_sounds[OTPV_ACT_SFX_TICK_BAR] = sounds[OTPV_ACT_SFX_TICK_BAR];
        want("nothing of a muted seat sounds", memcmp(s_sounds, sounds, sizeof sounds), 0);
      } else {
        want("a ghost's drum does not sound", s_sounds[OTPV_ACT_SFX_DON] == sounds[OTPV_ACT_SFX_DON] && s_sounds[OTPV_ACT_SFX_KA] == sounds[OTPV_ACT_SFX_KA], 1);
        want("its balloon does", s_sounds[OTPV_ACT_SFX_BALLOON], sounds[OTPV_ACT_SFX_BALLOON] + 1);
      }
      if (!below) seen[kind] = theirs();
    }
  }
  printf("     theirs: good %d ok %d bad %d rolls %d score %d combo %d\n", seen[0].counts[0], seen[0].counts[1], seen[0].counts[2], seen[0].counts[3], seen[0].counts[4], seen[0].counts[5]);
  want("a partner behind and once lost comes to the ghost's counts", memcmp(seen[0].counts, seen[1].counts, sizeof seen[0].counts), 0);
  want("and what came late was not shown", seen[1].judged < seen[0].judged, 1);
}

// ---------------------------------------------------------------- what is shared

// Somebody who strikes where the test says, up to a time it says.
static struct { double at[64]; int count, next, begun, left; double behind_ms; } s_hand;
static void hand_begin(void* of, OtpvGame* game, OtpvSeat* seat) { (void)of; (void)game; (void)seat; s_hand.next = 0; ++s_hand.begun; }
static void hand_play(void* of, OtpvGame* game, OtpvSeat* seat) {
  (void)of;
  const double to = game->song_ms - s_hand.behind_ms;
  while (s_hand.next < s_hand.count && s_hand.at[s_hand.next] <= to) strike_at(game, seat, s_hand.at[s_hand.next++], 0, 0, 0);
  advance_to(game, seat, to, 0);
}
static void hand_leave(void* of) { (void)of; ++s_hand.left; }
static SecondSeat s_hands = {.name = "Hand", .side = -1, .own_side = -1, .back = OTPV_SCREEN_SELECT, .begin = hand_begin, .play = hand_play, .leave = hand_leave};
static void hands(int shares, int behind) {
  memset(&s_hand, 0, sizeof s_hand);
  s_hands.course = course_index(&g.songs[0], 0);
  s_hands.shares = shares;
  s_hands.behind = behind;
  s_hands.muted = s_hands.stays = 0;
  play_with(&g, &s_hands);
}
static void run_to(double ms) { while (g.song_ms < ms) game_update(&g, FRAME, 0, 0, 0); }
static void hit_own(int times) {
  for (int i = 0; i < times; ++i) {
    p1->pad_faces = 1 << KEY_LEFT_DON | STRUCK_FIRST(KEY_LEFT_DON);
    game_update(&g, FRAME, 0, 0, 0);
  }
}

// A kusudama from 2 to 4 s in both, and one from 6 to 8 s that the easy chart has 250 ms later.
#define BALLS(oni, easy) \
  "TITLE:Balls\nBPM:120\nOFFSET:0\nCOURSE:Oni\nLEVEL:9\nBALLOON:" oni "\n#START\n,\n90000000,\n8,\n90000000,\n8,\n1,\n#END\n" \
  "COURSE:Easy\nLEVEL:3\nBALLOON:" easy "\n#START\n,\n90000000,\n8,\n0900000000000000,\n8,\n1,\n#END\n"

static const OtpvNote* ball(const OtpvSeat* seat, int i) { return &seat->chart.notes[i]; }

static void balls(void) {
  printf("one ball for two\n");
  write_song(BALLS("5,3", "7,4"));
  hands(1, 0);
  for (int i = 0; i < 4; ++i) s_hand.at[s_hand.count++] = 2200 + i * 50;
  s_hand.at[s_hand.count++] = 2600;
  open_play();
  want("one of both", g.balls.count == 1 && ball(p1, 0)->kind == OTPV_NOTE_KUSUDAMA && ball(p2, 0)->kind == OTPV_NOTE_KUSUDAMA, 1);
  want("without a partner it is a balloon", ball(p1, 1)->kind == OTPV_NOTE_BALLOON && ball(p2, 1)->kind == OTPV_NOTE_BALLOON && ball(p1, 1)->moji == 9, 1);
  run_to(2100);
  want("nobody has struck it", g.kusudama_active, 0);
  run_to(2400);
  want("theirs count", g.kusudama_active && kusudama_left(&g) == 12 - 4 && p2->rolls == 4 && !p1->rolls, 1);
  hit_own(6);
  want("with the player's", kusudama_left(&g) == 2 && !g.kusudama_popped && p1->rolls == 6, 1);
  want("past what one chart asks for", ball(p1, 0)->state == 0 && ball(p1, 0)->roll_hits == 6, 1);
  run_to(2640);
  want("one is left", kusudama_left(&g), 1);
  want("nobody's sound yet", s_sounds[OTPV_ACT_SFX_KUSUDAMA], 0);
  hit_own(1);
  want("the last breaks it for both", g.kusudama_popped && ball(p1, 0)->state == 4 && ball(p2, 0)->state == 4 && p1->rolls == 7, 1);
  want("and sounds once", s_sounds[OTPV_ACT_SFX_KUSUDAMA], 1);
  hit_own(1);
  want("nothing more counts", p1->rolls == 7 && g.balls.balls[0].hits == 12, 1);
  run_to(6100);
  hit_own(3);
  want("the other is popped by its own count", ball(p1, 1)->state == 4 && s_sounds[OTPV_ACT_SFX_BALLOON] == 1 && ball(p2, 1)->state == 0, 1);

  printf("one that is not finished\n");
  write_song(BALLS("5,3", "7,4"));
  hands(1, 0);
  s_hand.at[s_hand.count++] = 2200;
  open_play();
  run_to(3900);
  want("stands until its end", g.kusudama_active && kusudama_left(&g) == 11, 1);
  run_to(4100);
  want("and goes", !g.kusudama_active && ball(p1, 0)->state == 4 && ball(p2, 0)->state == 4 && !g.balls.balls[0].broken, 1);

  printf("one after another alone\n");
  write_song("TITLE:Balls\nBPM:120\nOFFSET:0\nCOURSE:Oni\nLEVEL:9\nBALLOON:3,3\n#START\n,\n90000000,\n8,\n90000000,\n8,\n1,\n#END\n");
  open_play();
  run_to(2100);
  hit_own(3);
  want("the first breaks", g.kusudama_popped && s_sounds[OTPV_ACT_SFX_KUSUDAMA] == 1, 1);
  run_to(6100);
  hit_own(1);
  want("the second comes in anew", g.kusudama_active && !g.kusudama_popped && kusudama_left(&g) == 2 && g.kusudama_first_s > 6, 1);

  printf("each their own\n");
  write_song(BALLS("5,3", "7,4"));
  hands(0, 1);
  s_hand.behind_ms = 200;
  for (int i = 0; i < 7; ++i) s_hand.at[s_hand.count++] = 2200 + i * 50;
  open_play();
  want("none is shared", g.balls.count == 0 && ball(p1, 0)->kind == OTPV_NOTE_KUSUDAMA, 1);
  run_to(2100);
  hit_own(5);
  want("the player's pops like a balloon", ball(p1, 0)->state == 4 && !g.kusudama_active && p1->balloon_pop_timer > 0 && s_sounds[OTPV_ACT_SFX_BALLOON] == 1, 1);
  want("theirs is not touched", ball(p2, 0)->state == 0, 1);
  run_to(2750);
  want("and by theirs", ball(p2, 0)->state == 4 && p2->rolls == 7 && p2->balloon_pop_timer > 0, 1);
}

// RemotePlayoutTests.AKusudamaShownAsABalloonCountsAsAKusudama: a branch that asks for big rolls alone counts a kusudama and
// no balloon. Popped by oneself like a balloon it still counts, for the partner here as for them alone with their ball.
static void counts_as_ball(void) {
  printf("each their own counts as a kusudama\n");
  static const char* const CONDITIONS[] = {"R,1,5", "RB,1,5", "R,1,6"};
  static const int COUNTS[] = {5, 1, 0, 40}, HITS[] = {3, 5, 9};
  int wrong = 0, routes[3] = {0};
  for (int run = 0; run < 3 * 4 * 3; ++run) {
    const char* const condition = CONDITIONS[run / 12];
    const int count = COUNTS[run / 3 % 4], hits = HITS[run % 3];
    char text[900], course[400];
    snprintf(course, sizeof course, "LEVEL:8\nBALLOON:%d,2,2,2\n#START\n3040,\n#SECTION\n9000000000000008,\n0,\n#BRANCHSTART %s\n#N\n9008,\n#E\n9008,\n#M\n9008,\n#BRANCHEND\n1000,\n#END\n", count, condition);
    snprintf(text, sizeof text, "TITLE:Remote\nBPM:120\nCOURSE:Oni\n%sCOURSE:Easy\n%s", course, course);
    int state[2][6];
    for (int alone = 0; alone < 2; ++alone) {
      write_song(text);
      if (!alone) hands(0, 0);
      double at[32];
      int n = 0;
      at[n++] = 0, at[n++] = 1040;
      for (int i = 0; i < hits; ++i) at[n++] = 2050 + 100 * i;
      at[n++] = 6000, at[n++] = 6100, at[n++] = 6200, at[n++] = 8000;
      if (alone) play_with(&g, NULL);
      p1->sel_course = course_index(&g.songs[0], 0);  // the partner's: each course has judge windows of its own
      open_play();
      OtpvSeat* const seat = alone ? p1 : p2;
      if (alone) seat->recorded = 1;  // as anyone plays it back
      else s_hand.count = 0;           // struck from here
      for (int i = 0; i < n; ++i) {
        run_to(at[i] - 20);
        strike_at(&g, seat, at[i], i == 1, 0, 0);
      }
      run_to(8300);
      const int now[6] = {seat->score, seat->rolls, seat->good, seat->bad, seat->max_combo, seat->branch.current};
      memcpy(state[alone], now, sizeof now);
    }
    const int big = count > 0 && hits > count ? count : hits, master = condition[strlen(condition) - 1] - '0';
    ++routes[state[0][5]];
    wrong += state[0][5] != (big >= master ? 2 : big >= 1) || memcmp(state[0], state[1], sizeof state[0]);
  }
  want("the branch it takes, and all else", wrong, 0);
  want("more than one branch was taken", routes[1] > 0 && routes[2] > 0, 1);
}

static void late(void) {
  printf("a balloon struck behind the chart\n");  // PlayerLane.HasLeft
#define LATE "TITLE:Late\nBPM:120\nOFFSET:0\nCOURSE:Oni\nLEVEL:9\n#START\n,\n1,\n,\n,\n#END\nCOURSE:Easy\nLEVEL:3\nBALLOON:9,2\n#START\n,\n70000000,\n8,\n7008,\n,\n#END\n"
  for (int shown = 0; shown < 2; ++shown) {
    write_song(LATE);
    hands(0, 1);
    s_hand.behind_ms = 400;
    s_hand.at[s_hand.count++] = shown ? 3500 : 3700;  // of 2000 to 4000
    s_hand.at[s_hand.count++] = 3800;
    open_play();
    run_to(4210);
    want("it counts", p2->rolls, 2);
    want(shown ? "the counter that was there goes on" : "it does not come back", p2->is_balloon_active, shown);
    if (shown) want("with the count", p2->active_balloon_rem, 7);
    run_to(4450);
    want("at its judged end nothing is left", p2->is_balloon_active, 0);
  }
  write_song(LATE);
  hands(0, 1);
  s_hand.behind_ms = 1600;
  s_hand.at[s_hand.count++] = 6100;  // of 6000 to 7500
  s_hand.at[s_hand.count++] = 6200;
  open_play();
  run_to(7850);
  want("popped too late: it sounds and is not seen", p2->rolls == 2 && s_sounds[OTPV_ACT_SFX_BALLOON] == 1 && !p2->is_balloon_active && p2->balloon_pop_timer == 0, 1);
}

// ---------------------------------------------------------------- in and out

static int s_over;
static void over(void* of, OtpvGame* game) { (void)of; ++s_over; switch_scene(game, OTPV_SCREEN_RESULT); }
static int not_there(void* of, const OtpvGame* game, const OtpvSeat* seat) { (void)of; (void)game; (void)seat; return 0; }

static void around(void) {
  printf("the way through\n");
  write_song(ONI EASY);
  g.settings.judge_custom = 1;
  g.settings.judge_offset_ms = 20;
  hands(1, 0);
  open_play();
  want("both are judged by the standard windows", !p1->played.judge_custom && !p2->played.judge_custom, 1);
  want("the offset is the player's", p1->played.judge_offset_ms == 20 && !p2->played.judge_offset_ms, 1);
  run_to(500);
  game_update(&g, FRAME, 0, 0, OTPV_BTN_START);
  want("it can be paused", g.paused, 1);
  want("not made a practice", g.pause.mode_offered, 0);
  for (int i = 0; i < 60; ++i) game_update(&g, FRAME, 0, 0, 0);
  restart_play(&g);
  for (int i = 0; i < 300 && (g.cover || !g.song_running); ++i) game_update(&g, FRAME, 0, 0, 0);
  want("and begun again, with them", g.second == &s_hands && s_hand.begun == 2 && !s_hand.left && p2->has_chart && p2->score == 0, 1);
  switch_scene(&g, way_back(&g));
  for (int i = 0; i < 300 && (g.cover || g.screen != OTPV_SCREEN_SELECT); ++i) game_update(&g, FRAME, 0, 0, 0);
  want("gone with the play", !g.second && s_hand.left == 1 && !p2->has_chart, 1);

  write_song(ONI EASY);
  hands(0, 0);
  s_hands.stays = 1;
  s_hands.ends = not_there;
  s_hands.over = over;
  open_play();
  run_to(500);
  const int start = OTPV_BTN_START | g.settings.keys[KEY_PAUSE] | g.settings.keys[KEY_RESTART];
  game_update(&g, FRAME, 0, 0, (uint32_t)start);
  want("one that stays is not stopped", !g.paused && !g.cover, 1);
  g.settings.drum_pad = 1;
  play_to_ending();
  want("who has not finished has no ending", p2->no_ending && !p1->no_ending, 1);
  for (int i = 0; i < 1200 && g.screen == OTPV_SCREEN_PLAY; ++i) game_update(&g, FRAME, 0, 0, 0);
  want("what follows is the mode's to say, once", s_over == 1 && g.screen == OTPV_SCREEN_RESULT, 1);
  want("both have a result", p1->res_seq.now >= 0 && p2->res_high_diff == 0 && p2->res_rank == score_rank_from_kiwami(p2->score, p2->kiwami_threshold), 1);
  want("the player's play alone is kept", s_sounds[OTPV_ACT_SAVE_SCORE], 1);
  s_hands.ends = NULL;
  s_hands.over = NULL;
  play_with(&g, NULL);

  write_song("TITLE:One\nBPM:120\nCOURSE:Oni\nLEVEL:9\n#START\n1111,\n#END\n");
  hands(0, 0);
  s_hands.course = 7;
  begin();
  want("a chart that is not there is no play", g.screen != OTPV_SCREEN_PLAY && !p1->has_chart, 1);
  play_with(&g, NULL);
}

// ---------------------------------------------------------------- drawn

extern void gfx_soft_clear(uint32_t color);
extern const uint32_t* gfx_soft_pixels(void);  // three floats a pixel
#define PIXELS ((size_t)OTPV_SCREEN_W * OTPV_SCREEN_H * 3)
static uint32_t* draw(void) {
  uint32_t* const out = (uint32_t*)malloc(PIXELS * 4);
  if (!out) exit(2);
  for (int i = 0; i < 2; ++i) {  // words come with the second frame they are asked for in
    gfx_soft_clear(OTPV_RGB(0, 0, 0));
    skin_frame();
    text_frame();
    if (g.screen == OTPV_SCREEN_RESULT) render_result(&g);
    else render_play(&g);
  }
  memcpy(out, gfx_soft_pixels(), PIXELS * 4);
  return out;
}
// How many pixels of the box in `a` are other ones `down` lower in `b`, by more than what the sums come to with other
// numbers in them. In pixels of the screen.
static int other(const uint32_t* a, const uint32_t* b, int x0, int y0, int x1, int y1, int down) {
  int n = 0;
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x) {
      float p[3], q[3];
      memcpy(p, a + ((size_t)y * OTPV_SCREEN_W + (size_t)x) * 3, sizeof p);
      memcpy(q, b + ((size_t)(y + down) * OTPV_SCREEN_W + (size_t)x) * 3, sizeof q);
      const float most = down ? 0.002f : 0.0f;
      n += fabsf(p[0] - q[0]) > most || fabsf(p[1] - q[1]) > most || fabsf(p[2] - q[2]) > most;
    }
  return n;
}

#define TWINS(course) "COURSE:" course "\nLEVEL:9\nBALLOON:5\n#START\n1020304011221122,\n500000000008000070000008,\n1212121212121212,\n,\n#END\n"
static void drawn(char** argv) {
  char path[600];
  skin_set_root(argv[2]);
  stage_set_root(argv[3]);
  static const char* const FONTS[3] = {"ui", "title", "zh"};
  static const int FACES[3] = {GFX_FONT_UI, GFX_FONT_TITLE, GFX_FONT_ZH};
  for (int i = 0; i < 3; ++i) {
    snprintf(path, sizeof path, "%s/%s.ttf", argv[4], FONTS[i]);
    gfx_font_load(FACES[i], path);
  }
  snprintf(path, sizeof path, "%s/faces.bin", argv[4]);
  ui_font_load_table(path);

  printf("drawn\n");
  pictures_at_once();
  static const double AT[] = {-200, 900, 2300, 3300, 4700};
  enum { TIMES = sizeof AT / sizeof *AT };
  uint32_t* alone[TIMES];
  int faded = 0;
  for (int kind = 0; kind < 4; ++kind) {  // alone, a ghost, a partner, and the player below a ghost
    write_song("TITLE:Twins\nBPM:120\nOFFSET:0\n" TWINS("Oni") TWINS("Easy"));
    p1->opt_speed = 10;
    g.settings.drum_pad = 0;  // it lies over the lower lane
    if (kind) {
      hands(kind != 2, kind == 2);
      s_hands.fade = kind == 2 ? 140 : 0;
      s_hands.own_below = kind == 3;
    }
    open_play();
    for (int i = 0; i < TIMES; ++i) {
      run_to(AT[i]);
      uint32_t* const now = draw();
      char what[64];
      // Lane and cover, from the lane's top edge to its bottom, at whole pixels.
      snprintf(what, sizeof what, "%.0f ms: the %s lane as alone", AT[i], kind == 3 ? "own" : "upper");
      // Nobody strikes: the same notes on both. Right of the drum.
      if (kind == 1) want(what, other(alone[i], now, 0, 140, 960, 270, 0), 0);
      if (kind == 2) want(what, other(alone[i], now, 0, 140, 960, 270, 0), 0);
      if (kind == 3) want(what, other(alone[i], now, 380, 146, 960, 262, 132), 0);
      snprintf(what, sizeof what, "%.0f ms: the lower like the upper", AT[i]);
      if (kind == 1 || kind == 2) want(what, other(now, now, kind == 2 ? 430 : 390, 146, 960, 262, 132), 0);
      if (kind == 2) faded += other(now, now, 390, 146, 430, 262, 132);
      if (!kind) alone[i] = now;
      else free(now);
    }
  }
  want("but before the judge, where a partner's fade", faded > 100, 1);
  s_hands.fade = 0;
  s_hands.own_below = 0;
  for (int i = 0; i < TIMES; ++i) free(alone[i]);
  play_with(&g, NULL);
}

// The details of two plays that were struck alike (Result.Enso.unity's TimingPage and TimingPage2P, 956 apart).
static int unlike(const uint32_t* now, int y0, int y1) {
  int n = 0;
  for (int y = y0; y < y1; ++y)
    for (int x = 24; x < 458; ++x) {
      float l[3], r[3];
      memcpy(l, now + ((size_t)y * OTPV_SCREEN_W + (size_t)x) * 3, sizeof l);
      memcpy(r, now + ((size_t)y * OTPV_SCREEN_W + (size_t)x + 478) * 3, sizeof r);
      n += fabsf(l[0] - r[0]) > 0.002f || fabsf(l[1] - r[1]) > 0.002f || fabsf(l[2] - r[2]) > 0.002f;
    }
  return n;
}
static void details(void) {
  printf("two boards of details\n");
  skin_evict("result/");  // around() has looked for some before there was a skin
  write_song(ONI EASY);
  hands(0, 0);
  s_hands.course = p1->sel_course;
  s_hands.both = 1;
  open_play();
  run_to(500);
  g.cover = 0;
  for (int i = 0; i < 2; ++i) {
    OtpvSeat* const seat = &g.seats[i];
    seat->hit_offset_count = 0;
    for (int k = 0; k < 40; ++k) seat->hit_offsets[seat->hit_offset_count++] = (float)(k % 9);
    for (int k = 0; k < seat->chart.note_count; ++k) seat->chart.notes[k].missed = 0;
  }
  finish_song(&g);
  preload_scene(&g);
  while (g.res_ms < 8000) game_update(&g, FRAME, 0, 0, 0);
  turn_pages(&g, 1);
  for (int i = 0; i < 30; ++i) game_update(&g, FRAME, 0, 0, 0);
  want("both are turned", g.screen == OTPV_SCREEN_RESULT && p1->res_page && p2->res_page && p1->calibration.known && p2->calibration.known, 1);

  for (int i = 0; i < 400 && !skin_ready("result/analysis_rounded.png"); ++i) free(draw()), usleep(5000);
  uint32_t* const paper = draw();
  int soft[2] = {0};  // the paper's corner in its rim: dark or light and no more, where it is not the picture's
  for (int y = 108; y < 120; ++y)
    for (int x = 25; x < 38; ++x)
      for (int b = 0; b < 2; ++b) {
        float p[3];
        memcpy(p, paper + ((size_t)y * OTPV_SCREEN_W + (size_t)(x + 478 * b)) * 3, sizeof p);
        soft[b] += p[1] > 0.1f && p[1] < 0.9f;
      }
  want("both panels have the picture's corners", soft[0] > 4 && soft[1] > 4, 1);
  free(paper);

  // ResultAnalysisView.DrawCalibration. Only the player's board names the keys, where a button does something.
  static const char* const STATES[] = {"the hint", "one is saved", "both are", "it could not be", "the offsets were changed", "under 1 ms", "no hits", "auto"};
  const OtpvSettings before = g.settings;
  const TimingCalibration played = p1->calibration;
  uint32_t* last = NULL;
  for (int state = 0; state < 8; ++state) {
    g.settings = before;
    for (int i = 0; i < 2; ++i) {
      OtpvSeat* const seat = &g.seats[i];
      TimingCalibration* const c = &seat->calibration;
      *c = played;
      c->audio_applied = state == 1 || state == 2;
      c->judge_applied = state == 2;
      seat->calibration_failed[0] = state == 3;
      if (state == 5) c->correction_ms = 0;
      if (state == 6) c->known = c->correction_ms = 0;
      if (state == 7) seat->auto_used = 1, c->known = c->correction_ms = 0;
    }
    if (state == 1 || state == 2) g.settings.audio_offset_ms += played.correction_ms;
    if (state == 2) g.settings.judge_offset_ms += played.correction_ms;
    if (state == 4) g.settings.audio_offset_ms += 1;
    const int lit = state == 0 || state == 1 || state == 3;
    uint32_t* const now = draw();
    want(STATES[state], lit ? unlike(now, 110, 437) + unlike(now, 472, 482) : unlike(now, 110, 482), 0);
    if (last) want("... is said", other(last, now, 520, 472, 920, 486, 0) > 50, 1);
    free(last);
    last = now;
  }
  free(last);
  p1->auto_used = p2->auto_used = 0;
  g.settings = before;
  s_hands.both = 0;
  play_with(&g, NULL);
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  s_dir = argv[1];
  beside();
  s_leaves = 5;
  beside();
  s_leaves = 0;
  balls();
  counts_as_ball();
  late();
  around();
  if (argc > 4) drawn(argv), details();
  game_fini(&g);
  printf(s_fail ? "FAILED\n" : "all ok\n");
  return s_fail;
}
