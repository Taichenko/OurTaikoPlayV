// A ghost battle (ghost_battle.c) from the match that was picked to the way back to the list, by the game's own frames.
// The recordings are played here first, as somebody else, and what came of that is what the server counted.
//   (objects of the game) ghost_battle_test <empty folder>
// Upstream: GhostMode.cs, ResultScene.SaveScores, ResultScene.HandleInput, and Tests' GhostBattleFlowTests.cs.
#include <stdlib.h>
#include <string.h>

#include "../src/online.h"

// The servers: the files of a song, and what is sent to them.
static OnlinePrepare s_files;
static int s_prepared, s_votes, s_best;
static void fake_prepare(const OtpvSongEntry* song) { s_prepared += !strcmp(song->online_id, "elsewhere"); }
static void fake_prepare_state(OnlinePrepare* out) { *out = s_files; }
static void fake_ask_vote(const OtpvSongEntry* song) { s_votes += !strcmp(song->online_id, "elsewhere"); }
static int fake_best_score(const OtpvSongEntry* song, int course, int side) { return !strcmp(song->online_id, "elsewhere") && course == 3 && side == 1 ? s_best : 0; }
static int fake_has_bests(void) { return s_best > 0; }
#define online_prepare fake_prepare
#define online_prepare_state fake_prepare_state
#define online_ask_vote fake_ask_vote
#define online_best_score fake_best_score
#define online_has_bests fake_has_bests
#include "play_test.h"
#include "../src/friends.h"
#include "../src/ghost_battle.h"
#include "../src/pictures.h"
#include "../src/replay.h"

static OtpvSeat* const p2 = &g.seats[1];
#define FRAME (1.0f / 60)

static int s_saved, s_saved_score;
static int listen(void* u, OtpvActionType a, const char* o, double f, OtpvSongEntry* s, int c, int sc, int cr, int r) {
  (void)u; (void)o; (void)f; (void)s; (void)c; (void)cr; (void)r;
  if (a == OTPV_ACT_SAVE_SCORE) ++s_saved, s_saved_score = sc;
  return 0;
}
static void frames(int n, uint32_t pressed) { for (int i = 0; i < n; ++i) game_update(&g, FRAME, 0, 0, i ? 0 : pressed); }

// Two sides of one course, with rolls, a balloon, a branch and notes ランダム can turn.
#define SONG \
  "TITLE:Two\nBPM:120\nOFFSET:-0.5\nCOURSE:Oni\nLEVEL:9\nBALLOON:6\n#START P1\n1212112211221122,\n3000400030004000,\n60000000,\n00000008,\n" \
  "70000000,\n00800000,\n#GOGOSTART\n1212112211221122,\n#GOGOEND\n#SECTION\n1111,\n#BRANCHSTART p,60,90\n#N\n1010,\n#E\n11101110,\n" \
  "#M\n1122112211221122,\n#BRANCHEND\n1212,\n#END\nBALLOON:4\n#START P2\n2020,\n1111,\n70000000,\n00800000,\n2222,\n1212,\n#END\n"
// A ball of both, and the notes after it.
#define BALL "TITLE:Ball\nBPM:120\nOFFSET:0\nCOURSE:Oni\nLEVEL:9\nBALLOON:5\n#START\n1111,\n90000000,\n8,\n1111,\n1,\n#END\n"

static char s_path[600];
static void write_song(const char* text) {
  snprintf(s_path, sizeof s_path, "%s/two.tja", s_dir);
  FILE* f = fopen(s_path, "wb");
  if (!f) { printf("cannot write %s\n", s_path); exit(2); }
  fputs(text, f);
  fclose(f);
  game_fini(&g);
  game_init(&g, s_dir, NULL, NULL, (OtpvCallbacks){listen, NULL});
  g.sel_song = 0;
  g.cover = 0;
  s_saved = s_submitted = s_prepared = s_votes = 0;
}

// Strikes what `seat` has before it: on time, some late, some not at all, and rolls every fourth frame.
static int s_frame, s_leaves = 11;
static void strike(const OtpvSeat* seat) {
  const double to = g.song_ms + FRAME * 1000;
  if (!g.song_running || g.ending_active || g.paused || g.cover) return;
  for (int i = 0; i < seat->chart.note_count; ++i) {
    const OtpvNote* n = &seat->chart.notes[i];
    if (n->state || !branch_active(&seat->chart, n->branch, n->route)) continue;
    if (note_is_long(n) ? to < n->time_ms || to >= n->end_ms || s_frame % 4 : i % s_leaves == s_leaves - 1 || to < n->time_ms + (i % 4 == 3 ? 55 : i % 9 == 8 ? 90 : 0)) continue;
    const int ka = n->kind == OTPV_NOTE_KA || n->kind == OTPV_NOTE_BIG_KA;
    p1->pad_faces = 1 << (ka ? KEY_LEFT_KA : KEY_LEFT_DON) | STRUCK_FIRST(ka ? KEY_LEFT_KA : KEY_LEFT_DON);
    return;
  }
}

typedef struct { int n[6]; } Six;  // what a server keeps of a play
static Six six(const OtpvSeat* s) { return (Six){{s->score, s->good, s->ok, s->bad, s->rolls, s->max_combo}}; }

// Somebody plays it alone, with settings of their own. What a server would hand out of that: the record, as text and back.
static Replay* recorded(Six* counts) {
  p1->sel_course = course_index(&g.songs[0], 3);
  p1->auto_play = 0;
  p1->opt_speed = 23;
  p1->opt_inverse = 1;
  p1->opt_display = 1;
  p1->opt_random = 1;
  g.settings.judge_offset_ms = 14;
  g.settings.audio_offset_ms = 30;
  g.songs[0].server = 1;  // only what a server is to get is recorded
  s_leaves = 11;
  begin();
  for (s_frame = 0; !g.ending_active && s_frame < 6000; ++s_frame) {
    strike(p1);
    game_update(&g, FRAME, 0, 0, 0);
  }
  *counts = six(p1);
  OnlinePlay play = make_play(&g, p1, 1);
  char* text = replay_write(&play, 0);
  Replay* out = text ? replay_parse(text, strlen(text)) : NULL;
  free(text);
  free_play(&play);
  g.settings.judge_offset_ms = 0;
  g.settings.audio_offset_ms = 0;
  s_leaves = 5;
  return out;
}

static GhostMatch* match_of(Replay* record, int side, long long score) {
  GhostMatch* m = (GhostMatch*)calloc(1, sizeof *m);
  m->record = record;
  m->song = g.songs[0];
  m->song.server = 1;
  snprintf(m->song.online_id, sizeof m->song.online_id, "elsewhere");
  m->song.tja_path[0] = m->song.ogg_path[0] = 0;
  m->song_at = -1;
  m->course = 3;
  m->side = side;
  m->server = 1;
  m->score = score;
  snprintf(m->nickname, sizeof m->nickname, "Rival");
  return m;
}

// The player's own, none of which is the recording's.
static void own_options(void) {
  g.settings.speed = g.own.speed = p1->opt_speed = 31;
  g.settings.vanish = g.own.vanish = p1->opt_display = 0;
  g.settings.inverse = g.own.inverse = p1->opt_inverse = 0;
  g.settings.random = g.own.random = p1->opt_random = 2;
  g.settings.neiro = g.own.neiro = p1->opt_neiro = 4;
  g.entry_auto_mode = 0;
  p1->auto_play = 1;
  p1->sel_course = 0;
  g.settings.judge_custom = 1;
}

static void files(int state) {
  memset(&s_files, 0, sizeof s_files);
  s_files.state = state;
  s_files.offset_sec = g.songs[0].offset_sec;  // the server's own, which is the chart's here
  if (state > 0) snprintf(s_files.tja_path, sizeof s_files.tja_path, "%s", s_path);
}
static int into_play(void) {
  int was = 0;
  for (int i = 0; i < 1200 && !(g.screen == OTPV_SCREEN_PLAY && g.song_running); ++i) {
    game_update(&g, FRAME, 0, 0, 0);
    was |= 1 << g.loading_over_ghost;
    if (i == 200 && !s_files.state) files(1);
  }
  return was == 7 && g.screen == OTPV_SCREEN_PLAY;
}
static void to_ending(int striking) {
  for (s_frame = 0; !g.ending_active && s_frame < 6000; ++s_frame) {
    if (striking) strike(p1);
    game_update(&g, FRAME, 0, 0, 0);
  }
}
static int into(OtpvScreen screen) {
  for (int i = 0; i < 2400 && (g.screen != screen || g.cover); ++i) game_update(&g, FRAME, 0, 0, 0);
  return g.screen == screen;
}
static int same(Six a, Six b) { return !memcmp(&a, &b, sizeof a); }

static void to_list(void) {
  g.screen = OTPV_SCREEN_ENTRY;
  switch_scene(&g, OTPV_SCREEN_GHOST_SELECT);
  into(OTPV_SCREEN_GHOST_SELECT);
}

static void finger(int x, int y, int to_x, int to_y) {
  game_pointer(&g, OTPV_POINTER_DOWN, x, y);
  for (int i = 1; i <= 4; ++i) {
    frames(1, 0);
    game_pointer(&g, OTPV_POINTER_MOVE, x + (to_x - x) * i / 4, y + (to_y - y) * i / 4);
  }
  game_pointer(&g, OTPV_POINTER_UP, to_x, to_y);
  frames(30, 0);
}
// ResultScene.BindAnalysis: the recording's board has both buttons too, with what its own mean asks for. Both boards
// show the details here, and do so again at the end.
static void recommended(void) {
  const OtpvSettings before = g.settings;
  g.settings.judge_offset_ms = 0;  // PlayScene.AddLane: a recording is judged without one
  const OtpvSettings plain = g.settings;
  want("it takes the offsets that were played with", p2->calibration.known && p2->calibration.played.audio_offset_ms == plain.audio_offset_ms && !p2->calibration.played.judge_offset_ms, 1);
  double sum = 0;
  for (int i = 0; i < p2->hit_offset_count; ++i) sum += p2->hit_offsets[i];
  want("and half of the recording's mean", p2->calibration.correction_ms, (int)round(sum / p2->hit_offset_count / 2));
  want("which is something", p2->calibration.correction_ms != 0, 1);
  const TimingCalibration theirs = p2->calibration, own = p1->calibration;

#define UNTOUCHED (!memcmp(&plain, &g.settings, sizeof plain) && !memcmp(&theirs, &p2->calibration, sizeof theirs) && !g.cover)
  frames(30, OTPV_BTN_TRI);
  frames(30, OTPV_BTN_SQUARE);
  want("the keys are the player's board's", UNTOUCHED, 1);
  finger(272 + 956, 904, 272 + 956 + 200, 904);
  want("a swipe from the button turns the page", !p2->res_page && UNTOUCHED, 1);
  finger(1400 + 73, 1039, 1400 + 73, 1039);
  want("and the switch turns it back", p2->res_page && UNTOUCHED, 1);
  frames(30, OTPV_BTN_R);
  want("a key turns both", !p1->res_page && !p2->res_page && UNTOUCHED, 1);
  frames(2, OTPV_BTN_R);
  tap(&g, 272 + 956, 904);
  want("nothing is applied while they turn", p2->res_page && p2->res_page_t < 1 && UNTOUCHED, 1);
  frames(30, 0);
  finger(482 + 956, 948, 482 + 956, 948);
  want("beside the buttons nothing", UNTOUCHED, 1);

  finger(272 + 956, 904, 272 + 956, 904);
  want("the left one is their audio offset", g.settings.audio_offset_ms, plain.audio_offset_ms + theirs.correction_ms);
  want("and no other", g.settings.judge_offset_ms == 0 && p2->calibration.audio_applied && !p2->calibration.judge_applied, 1);
  finger(272 + 956, 904, 272 + 956, 904);
  want("once", g.settings.audio_offset_ms, plain.audio_offset_ms + theirs.correction_ms);
  finger(692 + 956, 904, 692 + 956, 904);
  want("the right one their judge offset", g.settings.judge_offset_ms == theirs.correction_ms && g.settings.audio_offset_ms == plain.audio_offset_ms + theirs.correction_ms, 1);
  want("the player's own suggestion is as it was", !memcmp(&own, &p1->calibration, sizeof own), 1);
  g.settings = plain;
  p2->calibration = theirs;
  p2->calibration.known = p2->calibration.correction_ms = 0;
  finger(272 + 956, 904, 272 + 956, 904);
  want("without a hit there is nothing to apply", !memcmp(&plain, &g.settings, sizeof plain), 1);
  p2->calibration = theirs;
  g.settings = before;
}

static void through(int side) {
  printf("a battle on side %d of a song that no list has\n", side);
  write_song(SONG);
  if (side == 2) {  // it is the first one that a play alone has
    const char* second = strstr(SONG, "BALLOON:4");
    char alone[1024];
    snprintf(alone, sizeof alone, "TITLE:Two\nBPM:120\nOFFSET:-0.5\nCOURSE:Oni\nLEVEL:9\n%s", second);
    char* mark = strstr(alone, "START P2");
    memmove(mark + 5, mark + 8, strlen(mark + 8) + 1);
    write_song(alone);
  }
  Six server;
  Replay* record = recorded(&server);
  want("a record", record && record->input_count > 10 && record->version == 2, 1);
  printf("     score %d good %d ok %d bad %d rolls %d combo %d, %d turned\n", server.n[0], server.n[1], server.n[2], server.n[3], server.n[4], server.n[5], record->flipped_count);
  want("of all kinds", server.n[1] && server.n[2] && server.n[3] && server.n[4] && (side == 2 || record->flipped_count > 0), 1);
  const int flipped = record->flipped_count, *turned = record->flipped;
  write_song(SONG);
  s_best = side == 1 ? 1000 : 0;
  own_options();
  to_list();
  files(0);
  want("it begins", ghost_battle(&g, match_of(record, side, server.n[0])), 1);
  want("over the list, with the song's files on their way", g.screen == OTPV_SCREEN_LOADING && g.loading_over_ghost == 2 && s_prepared == 1, 1);
  want("the play comes once they are here", into_play(), 1);
  want("both have that side", p1->has_chart && p2->has_chart && p1->chart.note_count == p2->chart.note_count && g.second->own_side == side && g.second->side == side, 1);
  int equal = 1, odd = 0;
  for (int i = 0; i < p1->chart.note_count; ++i) {
    const OtpvNote *a = &p1->chart.notes[i], *b = &p2->chart.notes[i];
    int is = 0;
    for (int k = 0; k < flipped; ++k) is |= turned[k] == a->number;
    equal &= a->kind == b->kind && a->time_ms == b->time_ms;
    if (a->plain_kind >= 1 && a->plain_kind <= 4) odd += (a->kind == a->plain_kind) == (is != 1);
  }
  want("the same notes, turned as the recording says", equal && !odd, 1);
  want("the recording's options on both", p1->opt_speed == 23 && p1->opt_inverse && p1->opt_display && p1->opt_random == 1 && !p1->auto_play &&
       p2->opt_speed == 23 && p2->opt_inverse && p2->opt_display && !p2->auto_play, 1);
  want("the player's own drum, and none of theirs", p1->opt_neiro == 4 && p2->opt_neiro == NEIRO_MUTE, 1);
  want("the standard windows", !p1->played.judge_custom && !p2->played.judge_custom && !p2->played.judge_offset_ms, 1);
  PresenceActivity said;
  friends_activity(&g, &said);
  want("friends see a ghost battle", !strcmp(said.kind, "playing") && !strcmp(said.mode, "ghost") && !strcmp(said.chart, "elsewhere") && !strcmp(said.course, "Oni"), 1);

  g.settings.judge_offset_ms = p1->played.judge_offset_ms = 5;
  to_ending(1);
  const Six mine = six(p1);
  want("the recording comes to the server's numbers", same(six(p2), server), 1);
  if (!same(six(p2), server)) printf("     but: score %d good %d ok %d bad %d rolls %d combo %d\n", p2->score, p2->good, p2->ok, p2->bad, p2->rolls, p2->max_combo);
  want("the player has played", p1->good > 5 && !same(mine, server), 1);
  want("nothing is sent before the result", s_submitted == 0 && s_saved == 0, 1);

  into(OTPV_SCREEN_RESULT);
  submit_waiting(NULL);
  want("one score is sent", s_submitted, 1);
  const OnlinePlay* sent = &s_submission_seen;
  want("the player's, of that side", !strcmp(s_submitted_song, "elsewhere") && sent->side == side && sent->course == 3 && sent->good == mine.n[1] && sent->ok == mine.n[2] &&
       sent->bad == mine.n[3] && sent->rolls == mine.n[4] && sent->max_combo == mine.n[5], 1);
  want("with the options it was played with", sent->speed == 23 && sent->inverse == 1 && sent->display == 1 && sent->random == 1 && s_turned_count == flipped && s_recorded, 1);
  want("the device keeps none of a song it does not list", s_saved, 0);
  want("the plate says what the player is above", p1->res_high_diff, mine.n[0] - (side == 1 ? 1000 : 0));
  want("and all of the recording's", p2->res_high_diff, server.n[0]);
  want("the vote is asked about that song", s_votes, 1);
  friends_activity(&g, &said);
  want("and the result is seen as one", !strcmp(said.kind, "result") && !strcmp(said.mode, "ghost"), 1);

  // two boards, one player
  want("two boards", board_count(&g) == 2 && !on_right(&g, p1) && on_right(&g, p2), 1);
  while (p1->res_seq.now < RESULT_FADE_END_MS) game_update(&g, FRAME, 0, 0, 0);
  frames(1, OTPV_BTN_CIRCLE);
  want("the first press ends both reveals", p1->res_seq.message_done && p2->res_seq.message_done && !g.cover, 1);
  frames(30, OTPV_BTN_R);
  want("a key turns both pages", p1->res_page && p2->res_page, 1);
  tap(&g, 1400 - 73, 1039);
  want("a finger the one under it", p1->res_page && !p2->res_page, 1);
  tap(&g, 562 - 73, 1027);
  want("or the other", !p1->res_page && !p2->res_page, 1);
  frames(30, 0);
  frames(30, OTPV_BTN_L);
  want("both show the details", p1->res_page && p2->res_page, 1);
  const OtpvSettings before = g.settings;
  tap(&g, 272 + 956, 904);
  tap(&g, 692 + 956, 904);
  want("with an offset of the player's own, nothing is applied from their board", !memcmp(&before, &g.settings, sizeof before) && !g.cover, 1);
  recommended();
  frames(1, OTPV_BTN_CIRCLE);
  want("a press leads to the list, and applies nothing", g.cover && g.cover_to == OTPV_SCREEN_GHOST_SELECT && !memcmp(&before, &g.settings, sizeof before), 1);
  into(OTPV_SCREEN_GHOST_SELECT);
  want("the battle is over", g.screen == OTPV_SCREEN_GHOST_SELECT && !g.second && !p2->has_chart && s_submitted == 1, 1);
  want("the player's options are their own again", p1->opt_speed == 31 && !p1->opt_inverse && !p1->opt_display && p1->opt_random == 2 && p1->opt_neiro == 4 && p1->sel_course == 0, 1);
  g.settings.judge_custom = 0;
  s_best = 0;
}

static void listed(int side) {
  printf("a song that a list has on side 1, played on %d\n", side);
  write_song(SONG);
  Six server;
  Replay* record = recorded(&server);
  write_song(SONG);
  own_options();
  g.songs[0].server = 1;
  snprintf(g.songs[0].online_id, sizeof g.songs[0].online_id, "elsewhere");
  g.local_songs = 0;
  const int slot = course_index(&g.songs[0], 3);
  g.songs[0].courses[slot].side = 1;
  g.songs[0].courses[slot].best_score = 77;
  to_list();
  files(1);
  ghost_battle(&g, match_of(record, side, 0));
  into_play();
  to_ending(1);
  const int score = p1->score;
  into(OTPV_SCREEN_RESULT);
  submit_waiting(NULL);
  want("it is sent", s_submitted, 1);
  want("the device's best is of the listed side only", s_saved, side == 1);
  want("with the player's score", side == 1 ? s_saved_score == score : 1, 1);
  want("above what was there", p1->res_high_diff, side == 1 ? score - 77 : score);
}

static void again(void) {
  printf("paused, begun again, given up\n");
  write_song(SONG);
  Six server;
  Replay* record = recorded(&server);
  write_song(SONG);
  own_options();
  to_list();
  files(1);
  ghost_battle(&g, match_of(record, 1, server.n[0]));
  into_play();
  while (g.song_ms < 5000) game_update(&g, FRAME, 0, 0, 0);
  const int struck = p2->good;
  frames(60, OTPV_BTN_START);
  want("the pause stops both", g.paused && struck > 0 && !g.pause.mode_offered, 1);
  restart_play(&g);
  for (int i = 0; i < 600 && (g.cover || !g.song_running); ++i) game_update(&g, FRAME, 0, 0, 0);
  want("both begin again, with the recording's options", p2->score == 0 && p2->good == 0 && p1->opt_speed == 23 && p1->opt_inverse && !p1->auto_play, 1);
  to_ending(0);
  want("and it is the same play", same(six(p2), server), 1);
  want("of which the player has struck nothing", p1->good + p1->ok + p1->rolls == 0 && p1->bad > 0, 1);
  into(OTPV_SCREEN_RESULT);
  submit_waiting(NULL);
  want("one score", s_submitted == 1 && s_submission_seen.good == 0, 1);

  write_song(SONG);
  record = recorded(&server);
  write_song(SONG);
  own_options();
  to_list();
  files(1);
  ghost_battle(&g, match_of(record, 1, server.n[0]));
  into_play();
  while (g.song_ms < 3000) game_update(&g, FRAME, 0, 0, 0);
  switch_scene(&g, way_back(&g));
  into(OTPV_SCREEN_GHOST_SELECT);
  submit_waiting(NULL);
  want("given up: the list, and no score", g.screen == OTPV_SCREEN_GHOST_SELECT && !g.second && !s_submitted && !s_saved, 1);
}

static void balls(void) {
  printf("one ball for two\n");
  write_song(BALL);
  Six server;
  Replay* record = recorded(&server);
  want("popped alone", server.n[4], 5);
  write_song(BALL);
  own_options();
  to_list();
  files(1);
  ghost_battle(&g, match_of(record, 0, server.n[0]));
  into_play();
  want("they share it", g.balls.count, 1);
  while (g.song_ms < 3500) game_update(&g, FRAME, 0, 0, 0);
  want("the recording's five do not break it", p2->rolls == 5 && !g.kusudama_popped && kusudama_left(&g) == 5, 1);
  for (int i = 0; i < 5; ++i) {
    p1->pad_faces = 1 << KEY_LEFT_DON | STRUCK_FIRST(KEY_LEFT_DON);
    game_update(&g, FRAME, 0, 0, 0);
  }
  want("with the player's five it breaks for both", g.kusudama_popped && p1->rolls == 5 && p1->chart.notes[4].state == 4 && p2->chart.notes[4].state == 4, 1);
}

static void refused(void) {
  printf("what cannot be played\n");
  write_song(SONG);
  Six server;
  Replay* record = recorded(&server);
  write_song(SONG);
  own_options();
  to_list();
  GhostMatch* m = match_of(record, 1, 0);
  m->course = 1;
  want("a course the song does not have", ghost_battle(&g, m) == 0 && !g.second && g.screen == OTPV_SCREEN_GHOST_SELECT, 1);
  m->course = 3;
  m->record = NULL;
  want("no recording", ghost_battle(&g, m) == 0 && !g.second, 1);
  m->record = record;
  files(0);
  want("else it begins", ghost_battle(&g, m), 1);
  for (int i = 0; i < 300; ++i) game_update(&g, FRAME, 0, 0, 0);
  s_files.state = -1;
  snprintf(s_files.status, sizeof s_files.status, "NETWORK_TIMEOUT");
  frames(120, 0);
  want("the files did not come: it says so for a while", g.screen == OTPV_SCREEN_LOADING && g.second != NULL, 1);
  into(OTPV_SCREEN_GHOST_SELECT);
  want("and goes back to the list", g.screen == OTPV_SCREEN_GHOST_SELECT && !g.second && !s_submitted, 1);

  write_song(SONG);
  record = recorded(&server);
  write_song(SONG);
  own_options();
  to_list();
  files(1);
  snprintf(s_files.tja_path, sizeof s_files.tja_path, "%s/none.tja", s_dir);
  ghost_battle(&g, match_of(record, 1, 0));
  into(OTPV_SCREEN_GHOST_SELECT);
  want("nor with a chart that cannot be read", g.screen == OTPV_SCREEN_GHOST_SELECT && !g.second && !s_submitted, 1);
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  s_dir = argv[1];
  pictures_at_once();
  through(1);
  through(2);
  listed(1);
  listed(2);
  again();
  balls();
  refused();
  game_fini(&g);
  printf("%s\n", s_fail ? "FAILED" : "all ok");
  return s_fail;
}
