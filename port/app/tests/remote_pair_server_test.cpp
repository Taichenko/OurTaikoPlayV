// Remote two-player play between two whole games, each with one player who has nothing but the buttons and the screen: from
// Entry's board over the room, song select, the setup, the loading, the song and the two rows to the next song and out
// again, through real connections and grpc_server.py's room. Neither side is played by the test; what they do not see on
// their screens they do not know of each other. Each has a bad_line.py of its own on the way to the server.
//   remote_pair_server_test chart <file>      writes what the server says of the song
//   remote_pair_server_test <plan> <seat> <folder both have> <server> <port of the line's orders> <empty folder> <assets>
//                                                                                        (remote_pair_server_test.sh does)
// 1P has the four keys and the buttons, 2P their fingers wherever something can be touched. "own" and "partner" lines are
// what each says of a song: the script holds one side's against the other's.
// OTPV_SHOTS=<folder>: pictures of what is shown on the way.
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>

#include <cmath>
#include <cstring>
#include <map>
#include <set>

#include "../src/game.h"
#include "../src/modes.h"
#include "../src/remote_outcome.h"
#include "../src/remote_play.h"
#include "../src/room_link.h"
#include "../src/skin.h"
#include "../src/stage.h"
#include "../src/ui_font.h"
#include "duel_player.h"
#include "duel_site.h"
#include "plates_walk.h"
extern "C" {
#include "../src/don3d.h"
#include "../src/draw.h"
#include "../src/game_parts.h"
#include "../src/second_seat.h"
#include "../src/text.h"
extern void gfx_soft_clear(uint32_t color);
extern int gfx_soft_save_png(const char* path);
}

static int checks, failures;
static void where();
[[noreturn]] static void give_up() {  // each step stands on the one before
  printf("%s", site_logged.c_str());
  fflush(stdout);
  _exit(1);
}
#define CHECK(c)                                                              \
  do {                                                                        \
    ++checks;                                                                 \
    if (!(c)) printf("line %d: %s\n", __LINE__, #c), where(), give_up();     \
  } while (0)

#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define OTPV_SLOWER 3
#endif
#endif
#ifndef OTPV_SLOWER
#define OTPV_SLOWER 1
#endif

// ---------------------------------------------------------------- the game

static OtpvGame game;
static int own_seat, s_starts, s_stops, s_line;
static double s_zero;
static std::string s_plan, s_shared, s_shots;
static int on_action(void*, OtpvActionType act, const char*, double at, OtpvSongEntry*, int, int, int, int) {
  if (act == OTPV_ACT_START_SONG_AT) ++s_starts, s_zero = at;
  if (act == OTPV_ACT_STOP_SONG) ++s_stops;
  if (act == OTPV_ACT_RESUME_SONG || (act == OTPV_ACT_PAUSE_SONG && game.song_running)) ++failures, printf("the music is paused or resumed\n");
  return 0;
}
static const RemoteScreen& r() { return game.remote.screen; }
static const RemoteState& now() { return *game.remote.screen.now; }
static const RemoteRound* round_now() { return remote_play_now() ? &remote_play_now()->play : nullptr; }
static void where() {
  const RemoteState* const s = game.remote.on && r().now ? r().now : nullptr;
  printf("     screen %d, cover %d; session %d, phase %d, round %d; view %d; failure \"%s\"; song at %.0f; joined %d, login %d (%d, \"%s\"), card %d, settings %d\n", game.screen, game.cover, s ? s->status : -1, s ? s->room.phase : -1, s ? s->room.round : -1, r().view,
         r().failure, game.song_ms, game.entry_joined, game.login.open, game.login.stage, game.login.message, game.page_card.open, game.overlay.open);
}
static double wall() {
  timeval t;
  gettimeofday(&t, nullptr);
  return (double)t.tv_sec + t.tv_usec / 1e6;
}
static void draw() {
  skin_frame(), text_frame();
  game_prepare(&game);
  gfx_soft_clear(OTPV_RGB(0, 0, 0));
  game_render(&game);
}
static void shot(const char* name) {
  if (s_shots.empty()) return;
  static std::map<std::string, int> had;
  if (had[name]++) return;
  for (int i = 0; i < 40; ++i) draw();
  gfx_soft_save_png((s_shots + "/" + s_plan + "." + std::to_string(own_seat + 1) + "." + name + ".png").c_str());
}

// One frame in many is drawn, or fewer where that is so slow that the drum would miss its notes.
static double s_before;
static void frame(uint32_t pressed = 0) {
  static double draw_from;
  const double at = grpc_now();
  const float dt = (float)fmin(at - s_before, 0.05);
  s_before = at;
  game.told_sec = at;
  game.held = pressed;
  game.voice_playing = 0;
  const double clock = remote_play_clock_ms(&game);
  game_update(&game, dt, std::isnan(clock) ? 0 : clock, !std::isnan(clock), pressed);
  if (at >= draw_from) draw(), draw_from = grpc_now() + 0.15 + 8 * (grpc_now() - at);
  usleep(3000);
}
static bool until(const std::function<bool()>& done, double sec = 30, const std::function<uint32_t()>& presses = nullptr) {
  for (const double by = grpc_now() + sec * OTPV_SLOWER; grpc_now() < by;) {
    frame(presses ? presses() : 0);
    if (done()) return true;
  }
  return false;
}
static void wait(double sec) { until([] { return false; }, sec / OTPV_SLOWER); }

// What anybody can read of the two accounts: a title each, and the colours of their Dons.
static const char* const TITLES[2] = {"太鼓一番", "Katsu fan"};
static void site_knows_them() {
  for (int seat = 0; seat < 2; ++seat) {
    const std::string of = SITE + "/api/v2/users/" + std::string(32, seat ? 'c' : 'd');
    pages[of + "/nameplate"] = std::string("{\"title\":{\"name\":\"") + TITLES[seat] + "\",\"nameTranslations\":{},\"style\":\"gold\"}}";
    pages[of + "/don"] = std::string("{\"look\":{\"costume\":true,\"cos\":0,\"head\":0,\"body\":0,\"puchi\":0,\"colors\":[\"") + (seat ? "#7a3fd0" : "#2f9e44") + "\",\"#ffd43b\",\"#f8f9fa\"]},\"files\":[]}";
  }
}
// The partner as this game shows them; its own player is not touched by it.
static void looks_like_themselves() {
  CHECK(until([] { return game.remote.look_has == (ONLINE_PARTNER_PLATE | ONLINE_PARTNER_DON); }, 10));
  CHECK(!strcmp(game.remote.look_plate.title, TITLES[1 - own_seat]) && game.remote.look_plate.side == 1 - own_seat);
  CHECK(game.remote.look_don.look.color[0][0] == (own_seat ? 0x2f : 0x7a));
  int version = -1;
  OnlinePlate own;
  CHECK(online_plate(own_seat, &own, &version) && !strcmp(own.title, TITLES[own_seat]));
}

// ---------------------------------------------------------------- what the two tell each other outside the game, and the line

static void tell(const char* what, const std::string& text = "1") {
  const std::string path = s_shared + "/" + s_plan + "." + what;
  FILE* f = fopen((path + ".new").c_str(), "w");
  if (!f) exit(2);
  fputs(text.c_str(), f), fclose(f);
  rename((path + ".new").c_str(), path.c_str());
}
static std::string told(const char* what, double sec = 60) {
  char text[64] = "";
  until([&] {
    FILE* f = fopen((s_shared + "/" + s_plan + "." + what).c_str(), "r");
    if (!f) return false;
    if (!fgets(text, sizeof text, f)) text[0] = 0;
    return fclose(f), text[0] != 0;
  }, sec);
  return text;
}
static void order(const char* what) {
  const int s = socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in to = {};
  to.sin_family = AF_INET, to.sin_port = htons((uint16_t)s_line), to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  char done[8];
  CHECK(s >= 0 && !connect(s, (sockaddr*)&to, sizeof to) && send(s, what, strlen(what), 0) > 0 && recv(s, done, sizeof done, 0) > 0);
  close(s);
}

// ---------------------------------------------------------------- the player's hands

static bool fingers() { return own_seat == 1; }
static void finger(float x, float y) {
  game_pointer(&game, OTPV_POINTER_DOWN, (int)x, (int)y);
  frame();
  game_pointer(&game, OTPV_POINTER_UP, (int)x, (int)y);
  frame();
}
static bool on(int screen) { return game.screen == screen && !game.cover; }
static bool in_view(RemoteView view) { return on(OTPV_SCREEN_REMOTE) && r().view == view; }
static bool plays() { return game.screen == OTPV_SCREEN_PLAY && game.song_running; }
static bool rows() { return on(OTPV_SCREEN_RESULT) && remote_result_up(&game); }
static bool selecting() { return on(OTPV_SCREEN_SELECT) && game.remote.pick; }
static const Plates& buttons() { return game.screen == OTPV_SCREEN_RESULT ? game.remote.result : r().ui; }
static bool works(const char* key) {
  const int i = plates_find(&buttons(), key);
  return i >= 0 && buttons().plates[i].enabled;
}
static bool press(const char* key) {
  if (!works(key)) return printf("no %s\n", key), false;
  if (fingers()) {
    const Plate p = buttons().plates[plates_find(&buttons(), key)];
    finger(p.x, p.y);
    return true;
  }
  for (int i = 0; i < 12 && strcmp(plates_focused(&buttons()), key); ++i) frame(plates_walk(&buttons(), key));
  if (strcmp(plates_focused(&buttons()), key)) return printf("no way to %s\n", key), false;
  frame(OTPV_BTN_CIRCLE);
  return true;
}
static uint32_t strikes() { return duel_strikes(&game, (unsigned)own_seat + 1); }

// ---------------------------------------------------------------- Entry

static bool has_board() {
  for (int i = 0; i < game.entry_board_count; ++i) {
    CHECK(game.entry_boards[i] != ENTRY_WORLD);
    if (game.entry_boards[i] == ENTRY_REMOTE) return true;
  }
  return false;
}
static void sit_down() {
  int n = 0;
  CHECK(until([] { return on(OTPV_SCREEN_ENTRY) && game.entry_joined && game.entry_shown_at >= 0; }, 120, [&] { return ++n % 60 || game.entry_joined ? 0u : (uint32_t)OTPV_BTN_CIRCLE; }));
}
static void to_board(int board) {
  for (int i = 0; i < ENTRY_BOARDS && game.entry_boards[game.entry_focus] != board; ++i) frame(OTPV_BTN_DOWN), wait(0.3);
  CHECK(game.entry_boards[game.entry_focus] == board);
}
// The board is not announced. 1P finds it with the star button, 2P with the code on the settings' sidebar.
static void from_entry() {
  sit_down();
  CHECK(!has_board());
  if (own_seat == 0) {
    int x = 1900, y = 0;
    while (y < 300 && about_at(x, y, online_stars()) != ABOUT_STARS)
      if ((x -= 4) < 1200) x = 1900, y += 4;
    finger((float)x, (float)y);
    CHECK(game.page_card.open);
    frame(OTPV_BTN_CIRCLE);
  } else {
    static const uint32_t CODE[] = {OTPV_BTN_UP, OTPV_BTN_UP, OTPV_BTN_DOWN, OTPV_BTN_DOWN, OTPV_BTN_LEFT, OTPV_BTN_RIGHT, OTPV_BTN_LEFT, OTPV_BTN_RIGHT, OTPV_BTN_CIRCLE, OTPV_BTN_CROSS, OTPV_BTN_CIRCLE, OTPV_BTN_CROSS};
    to_board(ENTRY_SETTINGS);
    frame(OTPV_BTN_CIRCLE), wait(0.3);
    for (uint32_t key : CODE) frame(key), frame();
    CHECK(game.settings.remote_two_player && !game.settings.world_mode);
    frame(OTPV_BTN_CROSS);
  }
  CHECK(until([] { return game.cover != 0; }, 5) && until([] { return on(OTPV_SCREEN_ENTRY); }));
  sit_down();
  CHECK(has_board());
  to_board(ENTRY_REMOTE);
  wait(0.5);
  shot("board");
  frame(OTPV_BTN_CIRCLE);
  CHECK(until([] { return in_view(REMOTE_VIEW_MENU); }));
  shot("menu");
}
static void to_entry() {
  CHECK(until([] { return on(OTPV_SCREEN_ENTRY); }));
  CHECK(!game.remote.on && !game.second && remote_look()->status != REMOTE_CONNECTED);
}

// ---------------------------------------------------------------- the room

static void meet() {
  if (own_seat == 0) {
    CHECK(press("create") && until([] { return in_view(REMOTE_VIEW_WAITING); }));
    shot("waiting");
    CHECK(strlen(now().room.code) == 5);
    tell("room", now().room.code);
  } else {
    const std::string number = told("room");
    CHECK(press("join") && in_view(REMOTE_VIEW_CODE));
    for (char c : number) CHECK(press((std::string("key:") + c).c_str()));
    shot("number");
    CHECK(press("key:ok"));
  }
  CHECK(until([] { return now().has_met && (in_view(REMOTE_VIEW_CHOOSING) || selecting()); }));
  shot("met");
  CHECK(now().seat == own_seat);
}
static const WheelBoard* focus() { return wheel_focus(&game.wheel); }
static bool to(int kind) {
  for (int i = 0; i < 12 && focus()->kind != kind; ++i) frame(OTPV_BTN_RIGHT), wait(0.25);
  wait(0.4);
  return focus()->kind == kind;
}
static bool chooses() { return remote_is_chooser(&now()) != 0; }
static void pick() {
  if (chooses()) {
    CHECK(until(selecting));
    wait(0.6);
    shot("select");
    for (int i = 0; i < 2 && focus()->kind != WHEEL_SONG; ++i) to(WHEEL_FOLDER), frame(OTPV_BTN_CIRCLE), wait(0.7);
    CHECK(to(WHEEL_SONG) && game.songs[focus()->song].online_id == ID);
    frame(OTPV_BTN_CIRCLE);
  } else {
    CHECK(until([] { return in_view(REMOTE_VIEW_CHOOSING) || in_view(REMOTE_VIEW_SETUP); }));
    shot("theirs");
  }
  CHECK(until([] { return in_view(REMOTE_VIEW_SETUP); }, 60));
}
struct Way { int course, speed, inverse, display, random; };  // speed: presses of "+", or of "-" below 0
static Way s_way;
static void set_up(const Way& way) {
  s_way = way;
  wait(0.3);
  if (r().course != way.course) CHECK(press(way.course == 1 ? "course:1" : "course:3"));
  for (int i = 0; i < abs(way.speed); ++i) CHECK(press(way.speed < 0 ? "speed-" : "speed+"));
  for (int i = 0; i < 3 && r().options.inverse != way.inverse; ++i) CHECK(press("inverse"));
  for (int i = 0; i < 3 && r().options.display != way.display; ++i) CHECK(press("display"));
  for (int i = 0; i < 3 && r().options.random != way.random; ++i) CHECK(press("random"));
  CHECK(r().course == way.course && r().options.inverse == way.inverse && r().options.display == way.display && r().options.random == way.random);
  looks_like_themselves();
  wait(0.3);
  shot("setup");
}
static bool is_ready() { const RemoteMember* me = remote_me(&now()); return me && me->ready; }
static void ready() {
  CHECK(press("ready"));
  CHECK(until([] { return !in_view(REMOTE_VIEW_SETUP) || is_ready(); }));
}

// ---------------------------------------------------------------- the song

static int s_finished;  // songs of this player's whose score has to go up
static void starts() {
  CHECK(until([] { return game.screen == OTPV_SCREEN_LOADING && !game.cover; }, 60));
  if (until([] { return game.loading_timer > 1.6f || game.screen == OTPV_SCREEN_PLAY; }) && game.screen == OTPV_SCREEN_LOADING) shot("loading");
  CHECK(until(plays, 60));
  const OtpvSeat &own = game.seats[0], &theirs = game.seats[1];
  const RemoteSetup &mine = round_now()->seats[own_seat].setup, &other = round_now()->seats[1 - own_seat].setup;
  CHECK(own.chart.course_id == s_way.course && own.opt_inverse == s_way.inverse && own.opt_display == s_way.display && own.opt_random == s_way.random && own.opt_speed == mine.speed && !own.auto_play);
  CHECK(game.second->plate && !strcmp(game.second->plate->title, TITLES[1 - own_seat]) && game.second->dress);
  CHECK(theirs.chart.course_id == other.course && theirs.opt_speed == other.speed && theirs.opt_inverse == other.inverse && theirs.opt_display == other.display);
  CHECK(game.second && game.second->own_below == own_seat && s_zero == round_now()->zero_at);
  printf("zero %d %.6f\n", round_now()->round, wall() - grpc_now() + s_zero);
  // What the backdrop was drawn from, which is to be the same for both: nothing of the wheel, where only one has been.
  const StageAsk& ask = game.stage_ask;
  CHECK(ask.seed == round_now()->stage_seed && ask.seed && ask.count == 1 && ask.mode == STAGE_DOUBLE);
  std::lock_guard<std::mutex> lock(site_mutex);
  const size_t at = site_logged.rfind("backdrop (");
  CHECK(at != std::string::npos);
  if (at != std::string::npos) printf("backdrop %d seed %u, asked \"%s\", %s\n", round_now()->round, ask.seed, ask.presets[0], site_logged.substr(at, site_logged.find('\n', at) - at).c_str());
}
static void count(const char* whose, const RemoteStats& s) {
  printf("%s %d: score %d, good %d, ok %d, bad %d, combo %d, rolls %d, ad lib %d/%d, mines %d, gauge %.4f, cleared %d, crown %d\n", whose, remote_outcome()->round, s.score, s.good, s.ok, s.bad, s.max_combo, s.rolls, s.ad_lib_good,
         s.ad_lib_ok, s.mines, s.gauge, s.cleared, s.crown);
}
static double s_most_late;
static bool song_at(double ms) {
  return until([&] {
    if (round_now()) s_most_late = fmax(s_most_late, round_now()->delay_sec);
    return game.song_ms > ms;
  }, 60, strikes);
}
// A finger along the lane, with the touch drum and without: it is a stroke at most, and neither holds nor stops the song.
static void slides() {
  CHECK(song_at(3000));
  game.settings.drum_pad = own_seat == 0;
  const double from = game.song_ms;
  if (own_seat == 0) {
    CHECK(game_touch_drum(&game, 1500, 400) == 1);
    for (int x = 1500; x > 700; x -= 80) {
      frame();
      CHECK(!game_lane_slid(&game, 1500, 400, x, 400));
    }
  } else {
    CHECK(!game_touch_drum(&game, 1500, 660));
    game_pointer(&game, OTPV_POINTER_DOWN, 1500, 660), frame();
    for (int x = 1500; x > 700; x -= 80) game_pointer(&game, OTPV_POINTER_MOVE, x, 660), frame();
    game_pointer(&game, OTPV_POINTER_UP, 700, 660), frame();
  }
  CHECK(plays() && !game.paused && !game.practice.dragging && !game.practice.touched && game.song_ms > from);
  CHECK(song_at(5000));
  shot("drum");
  game.settings.drum_pad = 1;
}
static void ends(bool with_partner) {
  CHECK(until([] {
    if (round_now()) s_most_late = fmax(s_most_late, round_now()->delay_sec);
    return game.ending_active || game.screen != OTPV_SCREEN_PLAY;
  }, 90, strikes));
  shot("ending");
  CHECK(until(rows, 30));
  if (!remote_outcome()) return;
  ++s_finished;
  if (with_partner) {
    CHECK(until([] { return remote_outcome()->has_partner && remote_outcome()->has_recounted; }, 40));
    count("partner", remote_outcome()->partner);
    count("recounted", remote_outcome()->recounted);
  }
  count("own", remote_outcome()->own);
  CHECK(remote_outcome()->own.good > 0 && remote_outcome()->own.score == game.seats[0].score);
  printf("behind %.0f ms at most\n", s_most_late * 1000);
  s_most_late = 0;
  wait(0.5);
  shot("rows");
}
static void again() {
  CHECK(until([] { return works("again"); }));
  // Asked how the chart was before going on, whoever cleared it: once.
  CHECK(press("again"));
  if (until([] { return game.rating.open != 0; }, 0.3)) wait(0.7), frame(OTPV_BTN_CIRCLE);
  CHECK(until([] { return now().room.phase == REMOTE_SELECT || (remote_me(&now()) && remote_me(&now())->again); }));
}
// The way out of the result or of the room, which is asked about once.
static void leave() {
  CHECK(press("leave"));
  wait(0.4);
  CHECK(now().status == REMOTE_CONNECTED && room_toast_text(&r().toast)[0]);
  CHECK(press("leave"));
  if (until([] { return game.rating.open != 0; }, 0.3)) wait(0.7), frame(OTPV_BTN_CIRCLE);
}
// The room is over for this player; out by whatever the screen has.
static void go_home() {
  CHECK(until([] { return on(OTPV_SCREEN_ENTRY) || rows() || in_view(REMOTE_VIEW_ENDED) || in_view(REMOTE_VIEW_MENU); }, 40));
  if (game.screen == OTPV_SCREEN_ENTRY) return to_entry();
  if (rows()) {
    CHECK(until([] { return works("exit") || !rows(); }, 40));
    if (rows()) press("exit");
    if (until([] { return game.rating.open != 0; }, 0.3)) wait(0.7), frame(OTPV_BTN_CIRCLE);
    return to_entry();
  }
  CHECK(until([] { return in_view(REMOTE_VIEW_ENDED) || in_view(REMOTE_VIEW_MENU); }, 40));
  if (in_view(REMOTE_VIEW_ENDED)) shot("ended"), press("exit");
  else press("back");
  to_entry();
}
// What went up is this player's songs, each once, with its own match and place, and nothing of the partner's.
static void only_own_scores() {
  CHECK(until([] { return (int)scores_sent() >= s_finished; }, 15));
  wait(1);
  std::lock_guard<std::mutex> lock(site_mutex);
  CHECK((int)scores.size() == s_finished);
  std::set<std::string> matches;
  for (const std::string& body : scores) {
    const size_t at = body.find("\"match\":{\"id\":\"");
    CHECK(body[0] == (own_seat ? 'c' : 'd') && at != std::string::npos);
    if (at == std::string::npos) continue;
    matches.insert(body.substr(at + 15, 32));
    CHECK(body.find("\"seat\":" + std::to_string(own_seat + 1) + ",\"remote\":true}") != std::string::npos);
    CHECK(body.find("\"difficultyId\":13") != std::string::npos || body.find("\"difficultyId\":" + std::to_string(11 + own_seat)) != std::string::npos);
    printf("score %s\n", body.substr(at + 15, 32).c_str());
  }
  CHECK((int)matches.size() == s_finished);
}

// ---------------------------------------------------------------- the plans

static const Way PLAIN = {3, 0, 0, 0, 0};
static void a_song(const Way& way) { pick(), set_up(way), ready(), starts(), ends(true); }

// Three songs, whose turn it is changes; every option once, on either side; the second looked at closer.
static void songs() {
  static const Way WAYS[3][2] = {{{3, 0, 0, 0, 0}, {1, 3, 0, 0, 1}}, {{1, -2, 1, 0, 2}, {3, 0, 0, 1, 0}}, {{3, 2, 0, 1, 1}, {3, 1, 1, 0, 2}}};
  meet();
  for (int i = 0; i < 3; ++i) {
    CHECK(until([&] { return now().room.phase == REMOTE_SELECT && chooses() == (i % 2 == own_seat); }));
    pick(), set_up(WAYS[i][own_seat]), ready(), starts();
    if (!i) slides();
    ends(true);
    if (i == 1) {
      CHECK(press("details") && until([] { return game.remote.details == 2; }));
      wait(0.5);
      int n = 0;
      CHECK(until(rows, 15, [&] { return ++n % 60 ? 0u : (uint32_t)OTPV_BTN_CIRCLE; }));
    }
    if (i < 2) again();
  }
  if (own_seat == 0) leave();
  go_home();
}

// One song over a line that is slow, uneven and loses things: the script's part.
static void far_off() {
  meet();
  a_song({own_seat ? 1 : 3, 0, 0, 0, 1});
  if (own_seat == 1) leave();
  go_home();
}

static bool away() { return now().status == REMOTE_RECONNECTING; }
static bool back() { return now().status == REMOTE_CONNECTED; }
static bool partner_away() { const RemoteMember* p = remote_partner(&now()); return p && !p->connected; }
// Five seconds without a line at a step of the room, for the one it is cut for and as the other sees it.
static void without_line(int whose, const char* step, const std::function<bool()>& stays) {
  const auto cut_off = whose == own_seat ? away : partner_away;
  if (whose == own_seat) order("cut 5\n");
  CHECK(until(cut_off, 8) && stays());
  const double from = grpc_now();
  wait(0.3);
  shot((std::string("cut.") + step).c_str());
  CHECK(until([&] { return back() && !partner_away(); }, 14) && stays());
  printf("%s: back after %.1f s\n", step, grpc_now() - from);
}

static void cuts() {
  if (own_seat == 0) {  // alone, with the number already given away
    CHECK(press("create") && until([] { return in_view(REMOTE_VIEW_WAITING); }));
    const std::string number = now().room.code;
    order("cut 5\n");
    CHECK(until(away, 8) && until(back, 14) && in_view(REMOTE_VIEW_WAITING) && number == now().room.code);
    tell("room", number);
    CHECK(until([] { return now().has_met != 0; }));
  } else {
    meet();
  }
  CHECK(until([] { return own_seat ? in_view(REMOTE_VIEW_CHOOSING) && r().met : selecting(); }));
  without_line(0, "choosing", [] { return own_seat ? in_view(REMOTE_VIEW_CHOOSING) : selecting(); });
  pick();
  without_line(1, "setup", [] { return in_view(REMOTE_VIEW_SETUP); });
  set_up({own_seat ? 1 : 3, 1, 0, 0, 1});
  ready();
  CHECK(until([] { return game.screen == OTPV_SCREEN_LOADING; }, 60));
  without_line(0, "loading", [] { return game.screen == OTPV_SCREEN_LOADING || game.screen == OTPV_SCREEN_PLAY; });
  starts();
  CHECK(song_at(3000));
  if (own_seat == 1) order("cut 5\n");
  bool was = false;
  CHECK(until([&] {
    const RemoteRound* const n = round_now();
    if (!was && n && (own_seat ? n->line == REMOTE_LINE_AWAY : n->partner_state == REMOTE_PARTNER_AWAY)) was = true, shot("cut.play");
    return was && n && n->line == REMOTE_LINE_UP && n->partner_state != REMOTE_PARTNER_AWAY;
  }, 14, strikes) && plays());
  printf("play: back at %.0f ms of the song\n", game.song_ms);
  ends(true);
  // asked for the next song while the line is away: it is said once it is back
  if (own_seat == 0) {
    CHECK(until([] { return works("again"); }));
    order("cut 5\n");
    CHECK(until(away, 8) && rows());
    again();
    CHECK(until(back, 14));
  } else {
    CHECK(until(partner_away, 14) && rows());
    shot("cut.result");
    CHECK(until([] { return !partner_away(); }, 14));
    again();
  }
  pick(), set_up(PLAIN), ready(), starts(), ends(true);
  if (own_seat == 0) leave();
  go_home();
}

// The line is quiet for eight seconds, as one is whose Wi-Fi has gone: nobody says that it is broken.
static void quiet() {
  meet();
  pick(), set_up(PLAIN), ready(), starts();
  CHECK(song_at(2000));
  if (own_seat == 0) order("quiet 8\n");
  ends(true);
  if (own_seat == 0) leave();
  go_home();
}

// Away for longer than the server waits, in the middle of a long song: both play it to its end and keep their score.
static void lost() {
  meet();
  pick(), set_up(PLAIN), ready(), starts();
  CHECK(song_at(3000));
  if (own_seat == 1) order("cut 25\n");
  CHECK(until([] { return round_now() && (own_seat ? round_now()->line == REMOTE_LINE_LOST : round_now()->partner_state == REMOTE_PARTNER_LEFT); }, 30, strikes) && plays());
  printf("lost at %.0f ms of the song\n", game.song_ms);
  shot("lost");
  ends(false);
  CHECK(!remote_outcome()->has_partner && works("find") && works("exit") && !works("again"));
  go_home();
}

// The song is left: by the console going to sleep, and by START twice. Whoever stays plays on, and the room goes on.
static void leaves() {
  meet();
  // Asleep while it waits for the start: there is no song, for neither.
  pick(), set_up(PLAIN), ready();
  // 2P may have slept, and the room gone back, before 1P has so much as loaded.
  CHECK(until([] { return game.screen == OTPV_SCREEN_PLAY || (own_seat == 0 && in_view(REMOTE_VIEW_SETUP) && !is_ready()); }, 60) && !game.song_running);
  if (own_seat == 1) game.suspended = 1, frame(), game.suspended = 0;
  CHECK(until([] { return on(OTPV_SCREEN_REMOTE); }) && back() && !remote_outcome() && !s_starts);
  shot("slept");
  CHECK(until([] { return in_view(REMOTE_VIEW_SETUP) && !is_ready(); }));
  set_up(PLAIN), ready(), starts();
  if (own_seat == 1) {
    CHECK(song_at(3000));
    game.suspended = 1, frame(), game.suspended = 0;
    CHECK(until([] { return on(OTPV_SCREEN_REMOTE); }) && back() && !remote_outcome());
    CHECK(until([] { return in_view(REMOTE_VIEW_PARTNER_PLAYING); }, 5));
    shot("partner_plays");
    CHECK(until([] { return in_view(REMOTE_VIEW_OVER); }, 40));
    CHECK(press("again"));
  } else {
    CHECK(until([] { return round_now() && round_now()->partner_state == REMOTE_PARTNER_LEFT; }, 20, strikes) && plays());
    shot("left");
    ends(false);
    CHECK(remote_outcome()->partner_state == REMOTE_PARTNER_LEFT);
    again();
  }
  s_stops = 0;
  pick(), set_up(PLAIN), ready(), starts();
  if (own_seat == 0) {
    CHECK(song_at(2000));
    frame(OTPV_BTN_START);
    CHECK(song_at(3500) && plays());
    shot("asked");
    CHECK(song_at(6000) && plays());
    frame(OTPV_BTN_START);  // too late to be the second
    CHECK(song_at(7000) && plays());
    frame(OTPV_BTN_START);
    CHECK(until([] { return in_view(REMOTE_VIEW_PARTNER_PLAYING) || (OTPV_SLOWER > 1 && in_view(REMOTE_VIEW_OVER)); }) && s_stops == 1);
    CHECK(until([] { return in_view(REMOTE_VIEW_OVER); }, 40));
  } else {
    ends(false);
  }
  // 2P goes for good, from the two rows; 1P is told so in the room
  if (own_seat == 1) leave();
  else CHECK(until([] { return in_view(REMOTE_VIEW_ENDED); }) && !strcmp(now().code, "PARTNER_LEFT"));
  go_home();
}

// 2P cannot get the song. Both are told so where the setup is, and another try plays it.
static void lacks() {
  meet();
  if (own_seat == 1) {
    std::lock_guard<std::mutex> lock(site_mutex);
    pages[CHART + "/resources"] = "{}";
  }
  pick(), set_up(PLAIN), ready();
  CHECK(until([] { return in_view(REMOTE_VIEW_SETUP) && r().failure[0]; }, 60) && !is_ready() && !remote_outcome() && back());
  printf("told: %s\n", r().failure);
  shot("lacks");
  if (own_seat == 1) tell("read");  // before it is another song's setup
  else told("read");
  if (own_seat == 0) CHECK(press("change"));  // another song, or as here the same once more
  else CHECK(until([] { return in_view(REMOTE_VIEW_CHOOSING); }));
  if (own_seat == 1) site_has(SONG, AUDIO);
  a_song(PLAIN);
  // the partner goes from the setup of the next one
  again();
  pick();
  if (own_seat == 0) wait(5), leave();  // the other is to have got there from their result
  go_home();
}

// ----------------------------------------------------------------

int main(int argc, char** argv) {
  setvbuf(stdout, nullptr, _IOLBF, BUFSIZ);
  if (argc == 3) {
    FILE* f = fopen(argv[2], "w");
    return !f || fputs(chart_json().c_str(), f) < 0 || fclose(f);
  }
  if (argc < 8) return 2;
  alarm(280 * OTPV_SLOWER);
  s_plan = argv[1], own_seat = atoi(argv[2]) - 1, s_shared = argv[3], s_line = atoi(argv[5]);
  const std::string server = argv[4], dir = argv[6], assets = argv[7];
  s_shots = getenv("OTPV_SHOTS") ? getenv("OTPV_SHOTS") : "";
  lang_choose(LANG_ZH);
  skin_set_root((assets + "/skin").c_str());
  don3d_set_root((assets + "/skin").c_str());
  stage_set_root((assets + "/stage").c_str());
  static const char* const FACES[3] = {"ui.ttf", "title.ttf", "zh.ttf"};
  for (int i = 0; i < 3; ++i) gfx_font_load(i, (assets + "/fonts/" + FACES[i]).c_str());
  ui_font_load_table((assets + "/fonts/faces.bin").c_str());
  std::string song = SONG;
  if (s_plan == "lost")  // half a minute more of every side
    for (size_t at = 0; (at = song.find("#END\n", at)) != std::string::npos; at += 5 + 30 * 18) {
      std::string more;
      for (int i = 0; i < 30; ++i) more += "1000200010002000,\n";
      song.insert(at, more);
    }
  site_opens(true);
  site_knows_them();
  site_has(song, AUDIO);
  mkdir((dir + "/online").c_str(), 0755);
  if (!online_start((dir + "/online").c_str(), (assets + "/plate").c_str(), "", "device secret")) return 2;
  trades_answer(200, "1");
  CHECK(sign_in(own_seat ? "katsu" : "don", 1));
  site_answers(200, "{\"url\":\"" + server + "\",\"protocol\":1}");
  CHECK(wait_until([] { return online_connected() != 0; }));
  mkdir((dir + "/songs").c_str(), 0755);
  FILE* f = fopen((dir + "/songs/local.tja").c_str(), "w");
  fputs("TITLE:Local\nBPM:120\nCOURSE:Oni\nLEVEL:1\n#START\n1111,\n#END\n", f), fclose(f);
  const OtpvCallbacks cb = {on_action, nullptr};
  game_init(&game, (dir + "/songs").c_str(), nullptr, (dir + "/settings").c_str(), cb);
  s_before = grpc_now();
  from_entry();
  static const struct { const char* name; void (*run)(); } PLANS[] = {{"songs", songs}, {"near", far_off}, {"far", far_off}, {"farther", far_off}, {"cuts", cuts}, {"quiet", quiet}, {"lost", lost}, {"leaves", leaves}, {"lacks", lacks}};
  bool ran = false;
  for (const auto& plan : PLANS)
    if (s_plan == plan.name) plan.run(), ran = true;
  if (!ran) return 2;
  only_own_scores();
  remote_stop();
  game_fini(&game);
  online_stop();
  printf("%d checks, %d failed\n", checks, failures);
  if (failures) printf("%s", site_logged.c_str());
  return failures != 0;
}
