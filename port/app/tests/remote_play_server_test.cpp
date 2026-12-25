// Remote two-player play as a whole: the game itself with remote_play.c, its session and real connections, against another
// such process in a room of grpc_server.py. The site is the test's: the song's files, and the scores that go up. The song
// runs in real time, by the clock of the session as on the console (remote_play_clock_ms), and both strike as people do.
//   remote_play_server_test chart <file>      writes what the server says of the song
//   remote_play_server_test <plan> <seat> <room> <server> <empty folder> <assets>     (remote_play_server_test.sh does)
//   remote_play_server_test partner <seat> <room> <server> <empty folder> <assets> <song> <course>     plays in that room
//       until it ends, for the bench: the song's folder has chart.json, as the site's API has it, song.tja and song.ogg
// OTPV_SHOTS=<folder>: pictures of what is shown on the way.
#include <sys/stat.h>
#include <sys/time.h>
#include <zlib.h>

#include <cmath>
#include <cstring>
#include <map>

#include "../src/game.h"
#include "../src/remote_outcome.h"
#include "../src/remote_play.h"
#include "../src/room_link.h"
#include "../src/skin.h"
#include "../src/stage.h"
#include "../src/ui_font.h"
#include "duel_player.h"
#include "room_site.h"
extern "C" {
#include "../src/draw.h"
#include "../src/game_parts.h"
#include "../src/second_seat.h"
#include "../src/text.h"
extern void gfx_soft_clear(uint32_t color);
extern int gfx_soft_save_png(const char* path);
}

static int checks, failures;
#define CHECK(c)                                                     \
  do {                                                               \
    ++checks;                                                        \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } \
  } while (0)

// ---------------------------------------------------------------- the song

// Two different sides, everything that is counted, a branch that a middling player's percentage decides, ten seconds.
#define SONG_HEAD "TITLE:Duel\nSUBTITLE:--Both\nBPM:240\nWAVE:x.ogg\nOFFSET:-1.5\n"
#define SONG_ONI(a, b) \
  "COURSE:Oni\nLEVEL:9\nBALLOON:5,8\n#START P1\n1010201020102210,\n3000400010201120,\n500000000008" a ",\n70000000800F1020,\n9000000000000000,\n0000000080001020,\n#SECTION\n" \
  "1212112211221122,\n#BRANCHSTART p,50,85\n#N\n1000200010002000,\n#E\n1010201010102010,\n#M\n1120112011201120,\n#BRANCHEND\n10C0201010102010,\n3000400030004000,\n#END\n" \
  "BALLOON:4,6\n#START P2\n2020102010201120,\n4000300020102210,\n600000000008" b ",\n70000000800F2010,\n9000000000000000,\n0000000080002010,\n#SECTION\n" \
  "2121221122112211,\n#BRANCHSTART p,50,85\n#N\n2000100020001000,\n#E\n2020102020201020,\n#M\n2210221022102210,\n#BRANCHEND\n20C0102020201020,\n4000300040003000,\n#END\n"
#define SONG_NORMAL \
  "COURSE:Normal\nLEVEL:5\nBALLOON:4,6\n#START\n1000100010002000,\n1000200030000000,\n500000000008000000000000,\n7000000080001000,\n9000000000000000,\n0000000080001000,\n" \
  "1010200010102000,\n1000200010002000,\n1010200010102000,\n3000300040004000,\n1010,\n#END\n"
static const char SONG[] = SONG_HEAD SONG_ONI("1000", "2000") SONG_NORMAL;
static const char OTHER_SONG[] = SONG_HEAD SONG_ONI("1010", "2000") SONG_NORMAL;  // one note more, for 1P
static const char NO_ONI[] = SONG_HEAD SONG_NORMAL;
static const std::string AUDIO = "the music, which nobody plays here", SITE = "https://net.ourtaiko.org";
static std::string ID(32, '7'), CHART = SITE + "/api/v2/sources/fanmade/charts/" + ID, s_chart;  // the last: another song's

static std::string sha(const std::string& data) {
  NetHash h;
  h.add(data.data(), data.size());
  std::string out;
  char two[3];
  for (unsigned char c : h.digest()) snprintf(two, sizeof two, "%02x", c), out += two;
  return out;
}
static std::string difficulty(int id, const char* course, const char* side, int level) {
  return "{\"id\":" + std::to_string(id) + ",\"chartHash\":\"v2:" + sha(std::to_string(id)) + "\",\"course\":\"" + course + "\",\"side\":\"" + side + "\",\"level\":" + std::to_string(level) +
         ",\"maker\":\"\",\"branching\":true}";
}
static std::string chart_json(const std::string& audio = AUDIO) {
  if (!s_chart.empty()) return s_chart;
  return "{\"id\":\"" + ID + "\",\"numberId\":7,\"title\":\"Duel\",\"subtitle\":\"--Both\",\"maker\":\"\",\"titleTranslations\":{\"zh\":\"对决\"},\"subtitleTranslations\":{},\"bpm\":240,"
         "\"offset\":-1.5,\"demoStart\":0,\"audioHash\":\"" + sha(audio) + "\",\"categoryIds\":[\"pop\"],\"difficulties\":[" +
         difficulty(11, "Oni", "p1", 9) + "," + difficulty(12, "Oni", "p2", 8) + "," + difficulty(13, "Normal", "single", 5) + "]}";
}
static std::string gzip(const std::string& data) {
  z_stream z = {};
  deflateInit2(&z, 6, Z_DEFLATED, 31, 8, Z_DEFAULT_STRATEGY);
  std::string out(deflateBound(&z, data.size()) + 32, 0);
  z.next_in = (Bytef*)data.data(), z.avail_in = (uInt)data.size();
  z.next_out = (Bytef*)&out[0], z.avail_out = (uInt)out.size();
  deflate(&z, Z_FINISH);
  out.resize(z.total_out);
  deflateEnd(&z);
  return out;
}

// ---------------------------------------------------------------- the site

static std::map<std::string, std::string> pages;  // with site_mutex
static std::vector<std::string> scores;           // the bodies that went up, likewise
static std::string resource(const std::string& data, const char* extension, const char* type) {
  const std::string path = "fanmade/" + sha(data) + extension;
  pages["https://mirror.example/" + path] = data;
  return "{\"path\":\"" + path + "\",\"sha256\":\"" + sha(data) + "\",\"size\":" + std::to_string(data.size()) + ",\"contentType\":\"" + type + "\"}";
}
// The song's files as this player's site has them.
static void site_has(const std::string& tja, const std::string& audio) {
  std::lock_guard<std::mutex> lock(site_mutex);
  pages[CHART + "?by=id"] = chart_json(audio);
  pages[CHART + "/resources"] = "{\"chartId\":\"" + ID + "\",\"resources\":{\"tja\":" + resource(tja, ".tja", "text/plain") + ",\"audio\":" + resource(audio, ".ogg", "audio/ogg") + "}}";
}
static void site_opens(bool takes_remote) {
  pages[SITE + "/api/v2/distribution/source"] = "{\"baseUrl\":\"https://mirror.example/\"}";
  pages[SITE + "/api/v2/game/sources?parts=catalog,dans"] =
      gzip(std::string("{\"sources\":[{\"id\":\"fanmade\",\"name\":\"Fanmade\",\"catalog\":{\"categories\":[{\"id\":\"pop\",\"title\":\"Pop\",\"titleTranslations\":{},\"genre\":\"J-POP\"}],\"charts\":[") + chart_json() + "],\"playlists\":[],\"genreFrame\":10," +
           (takes_remote ? "\"remoteScoreMatchVersion\":1," : "") + "\"danVersion\":1}}]}");
  site_more = [](const NetRequest& r, NetReply* out) {
    if (r.method == "POST" && r.url == SITE + "/api/v2/sources/fanmade/game/scores") {
      scores.push_back(std::string(1, r.bearer[0]) + " " + r.body);
      out->body = "{\"id\":\"s\",\"songId\":\"" + ID + "\",\"course\":\"Oni\",\"side\":\"p1\",\"score\":1,\"good\":1,\"ok\":0,\"bad\":0,\"drumroll\":0,\"max_combo\":1,\"ClearStatus\":1,\"scoreRank\":1,\"isLatest\":true}";
      return true;
    }
    const auto at = pages.find(r.url);
    if (at == pages.end()) return false;
    out->body = at->second;
    return true;
  };
}
static size_t scores_sent() {
  std::lock_guard<std::mutex> lock(site_mutex);
  return scores.size();
}

// ---------------------------------------------------------------- the game

static OtpvGame game;
static int own_seat, s_saved, s_started, s_stopped;
static double s_zero;  // of the last OTPV_ACT_START_SONG_AT
static std::string s_shots, s_plan;
static int on_action(void*, OtpvActionType act, const char*, double at, OtpvSongEntry*, int, int, int, int) {
  if (act == OTPV_ACT_SAVE_SCORE) ++s_saved;
  if (act == OTPV_ACT_START_SONG_AT) ++s_started, s_zero = at;
  if (act == OTPV_ACT_STOP_SONG) ++s_stopped;
  if (act == OTPV_ACT_RESUME_SONG || (act == OTPV_ACT_PAUSE_SONG && game.song_running)) ++failures, printf("the music is paused or resumed\n");
  return 0;
}
static double wall() {
  timeval t;
  gettimeofday(&t, nullptr);
  return (double)t.tv_sec + t.tv_usec / 1e6;
}
static void shot(const char* name) {
  if (s_shots.empty()) return;
  static std::map<std::string, int> had;
  if (had[name]++) return;
  for (int i = 0; i < 40; ++i) {  // until the pictures and the text of it are there
    skin_frame(), text_frame();
    gfx_soft_clear(OTPV_RGB(0, 0, 0));
    game_render(&game);
    if (!i) usleep(1000);
  }
  gfx_soft_save_png((s_shots + "/" + s_plan + "." + std::to_string(own_seat + 1) + "." + name + ".png").c_str());
}

static DuelPlayer player;
static std::vector<std::string> notices;
static double s_before, s_late;
static void frame(uint32_t pressed = 0) {
  const double now = grpc_now();
  const float dt = (float)fmin(now - s_before, 0.05);
  s_before = now;
  game.told_sec = now + s_late;
  if (!remote_play_on()) {
    const RemoteState* const s = remote_look();
    RemoteEvent e;
    while (remote_take(&e))
      if (e.kind == REMOTE_NOTICE) notices.push_back(e.code);
    game.seats[0].opt_speed = 13;  // the player's own
    if (!game.cover && !remote_play_launch(&game, s, OTPV_SCREEN_SELECT)) duel_room(&player, s);
  } else if (game.screen == OTPV_SCREEN_SELECT && !game.cover) {
    remote_play_launch(&game, nullptr, OTPV_SCREEN_SELECT);
  }
  const double clock = remote_play_clock_ms(&game);
  game_update(&game, dt, std::isnan(clock) ? 0 : clock, !std::isnan(clock), pressed);
  usleep(4000);
}
static bool until(const std::function<bool()>& done, double sec = 40, const std::function<uint32_t()>& presses = nullptr) {
  for (const double by = grpc_now() + sec; grpc_now() < by;) {
    frame(presses ? presses() : 0);
    if (done()) return true;
  }
  return false;
}
static bool idle() { return !remote_play_on() && game.screen == OTPV_SCREEN_SELECT && !game.cover; }
static uint32_t strikes() { return duel_strikes(&game, (unsigned)own_seat + 1); }
static const RemoteRound* round_now() { return remote_play_now() ? &remote_play_now()->play : nullptr; }
static bool playing() { return game.screen == OTPV_SCREEN_PLAY && game.song_running; }
static bool has_notice(const char* code) {
  for (const std::string& n : notices)
    if (n == code) return true;
  return false;
}
static int own_course, own_random;

static bool starts() {  // a song, up to its first note
  if (!until([] { return game.screen == OTPV_SCREEN_LOADING && !game.cover; })) return false;
  CHECK(game.second && game.second->own_below == own_seat && game.second->shares == 0 && !game.seats[0].auto_play);
  if (!until([] { return game.screen == OTPV_SCREEN_PLAY && !game.intro_curtain; })) return false;
  CHECK(!playing() && game.seats[0].chart.course_id == own_course && game.seats[1].has_chart);
  shot("waiting");
  if (!until(playing)) return false;
  CHECK(s_started == 1 && s_zero == round_now()->zero_at);
  printf("zero %d %.6f\n", round_now()->round, wall() - grpc_now() + s_zero);
  s_started = 0;
  return true;
}

// Up to the song's last note and into the result, where it waits for what is due.
static void ends(bool with_partner) {
  if (game.screen == OTPV_SCREEN_PLAY) CHECK(until([] { return game.ending_active; }, 90, strikes));
  CHECK(until([] { return game.screen == OTPV_SCREEN_RESULT && !game.cover; }));
  const RemoteOutcome* o = remote_outcome();
  CHECK(o && o->seat == own_seat && (!s_chart.empty() || !strcmp(o->title, "对决")) && strlen(o->match) == 32 && o->own.score == game.seats[0].score && o->own.good == game.seats[0].good);
  if (!o) return;
  if (with_partner) {
    CHECK(until([] { return remote_outcome()->has_partner && remote_outcome()->has_recounted; }, 20));
    char differs[256];
    CHECK(remote_differences(&o->partner, &o->recounted, differs, sizeof differs) == 0);
    if (differs[0]) printf("differs: %s\n", differs);
    CHECK((!s_chart.empty() || (o->partner.good > 10 && o->partner.rolls > 3)) && o->partner.gauge == o->recounted.gauge);
  } else {
    CHECK(!o->has_partner && !o->has_recounted);
  }
  printf("own %d (%d/%d/%d, %d rolls, combo %d, gauge %.0f), partner %d (%d/%d/%d, %d rolls, combo %d), %.0f ms behind\n", o->own.score, o->own.good, o->own.ok, o->own.bad, o->own.rolls,
         o->own.max_combo, o->own.gauge, o->partner.score, o->partner.good, o->partner.ok, o->partner.bad, o->partner.rolls, o->partner.max_combo, round_now() ? round_now()->delay_sec * 1000 : 0);
  shot("result");
}
static std::string s_match;
static void to_the_room() {
  s_match = remote_outcome() ? remote_outcome()->match : "";
  int frames = 0;
  CHECK(until(idle, 40, [&] { return ++frames % 40 ? 0u : (uint32_t)OTPV_BTN_CIRCLE; }));
  const OtpvSeat& own = game.seats[0];
  CHECK(own.opt_speed == 13 && !own.opt_inverse && !own.opt_random);  // the player's own again
}
// One score went up for it, the player's, with its match and place.
static void one_score(size_t before, int block = 0) {
  CHECK(until([&] { return scores_sent() > before; }, 10));
  for (int i = 0; i < 100; ++i) frame();
  std::lock_guard<std::mutex> lock(site_mutex);
  CHECK(scores.size() == before + 1);
  const std::string& body = scores.back();
  const std::string match = ",\"match\":{\"id\":\"" + s_match + "\",\"seat\":" + std::to_string(own_seat + 1) + ",\"remote\":true}";
  CHECK(body[0] == (own_seat ? 'c' : 'd') && s_match.size() == 32 && body.find(match) != std::string::npos);
  CHECK(body.find("\"difficultyId\":" + std::to_string(block ? block : own_course == 1 ? 13 : 11 + own_seat)) != std::string::npos);
}
static void plays_with(int course, int speed, int inverse, int display, int random) {
  own_course = course, own_random = random;
  player.course = course, player.speed = speed, player.inverse = inverse, player.display = display, player.random = random;
}

// ---------------------------------------------------------------- the plans

static void songs() {
  const int own[4][5] = {{3, 10, 0, 0, 0}, {1, 20, 1, 0, 1}, {3, 15, 0, 1, 2}, {3, 10, 0, 0, 0}}, theirs[4][5] = {{3, 25, 0, 0, 1}, {3, 10, 0, 1, 0}, {1, 10, 1, 0, 2}, {3, 10, 0, 0, 0}};
  const auto next = [&](int i) { const int* const w = own_seat ? theirs[i] : own[i]; plays_with(w[0], w[1], w[2], w[3], w[4]); };
  next(0);
  for (int i = 0; i < 3; ++i) {
    const int* const w = own_seat ? theirs[i] : own[i];
    const size_t before = scores_sent();
    s_saved = 0;
    CHECK(starts());
    CHECK(game.seats[0].opt_speed == w[1] && game.seats[0].opt_inverse == w[2] && game.seats[0].opt_random == w[4]);
    const int* const t = own_seat ? own[i] : theirs[i];
    CHECK(game.seats[1].chart.course_id == t[0] && game.seats[1].opt_speed == t[1] && game.seats[1].opt_inverse == t[2]);
    CHECK(until([] { return game.song_ms > 6000; }, 30, strikes));
    shot(i ? "other" : "playing");
    ends(true);
    CHECK(!game.seats[1].no_ending);
    const int block = w[0] == 1 ? 13 : 11 + own_seat;
    next(i + 1);  // the room goes on as soon as both are back in it
    to_the_room();
    CHECK(s_saved == (block != 12));  // the device's list has 1P's side of the course alone
    one_score(before, block);
  }
}

static void cut() {
  plays_with(own_seat ? 1 : 3, 10, 0, 0, 1);
  CHECK(starts());
  bool away = false, lost = false;
  CHECK(until([&] {
    const RemoteRound* r = round_now();
    if (r && (own_seat ? r->line : r->partner_state == REMOTE_PARTNER_AWAY) && !away) away = true, shot("away");
    lost |= r && r->line == REMOTE_LINE_LOST;
    return away && r->line == REMOTE_LINE_UP && r->partner_state != REMOTE_PARTNER_AWAY;
  }, 20, strikes));
  CHECK(away && !lost && playing());
  ends(true);
  const size_t before = scores_sent();
  to_the_room();
  if (before == 0) one_score(0);
}

static void leaves() {  // this server takes no score of a remote play yet
  plays_with(3, 10, 0, 0, 0);
  CHECK(starts());
  if (own_seat) {
    CHECK(until([] { return game.song_ms > 3000; }, 20, strikes));
    frame(OTPV_BTN_START);
    CHECK(until([] { return game.song_ms > 4500; }, 20, strikes) && playing());  // once is not twice
    shot("leave");
    CHECK(until([] { return game.song_ms > 7000; }, 20, strikes) && playing());  // and too late is once again
    frame(OTPV_BTN_START), frame(), frame(OTPV_BTN_START);
    CHECK(until(idle) && s_stopped > 0 && !remote_outcome() && !s_saved);
    CHECK(remote_look()->status == REMOTE_CONNECTED);
    return;
  }
  CHECK(until([] { return round_now() && round_now()->partner_state == REMOTE_PARTNER_LEFT; }, 20, strikes) && playing());
  shot("left");
  ends(false);
  CHECK(remote_outcome()->partner_state == REMOTE_PARTNER_LEFT && !remote_outcome()->own_record && game.seats[1].no_ending);
  to_the_room();
  for (int i = 0; i < 300; ++i) frame();
  CHECK(!scores_sent());
}

static void voided() {
  plays_with(3, 10, 0, 0, 0);
  if (!own_seat) {  // it hears of it before the music begins
    CHECK(until([] { return playing(); }));
    CHECK(until([] { return game.cover != 0; }, 5) && grpc_now() < s_zero && !remote_outcome());
    CHECK(until(idle) && until([] { return has_notice("START_VOIDED"); }));
    return;
  }
  CHECK(starts());
  CHECK(until([] { return game.song_ms > 0; }, 20, strikes) && playing() && round_now()->line == REMOTE_LINE_AWAY && !round_now()->voided);
  CHECK(until([] { return game.screen == OTPV_SCREEN_SELECT; }, 20, strikes) && !game.ending_active && !remote_outcome());
  CHECK(until(idle) && !s_saved && !scores_sent());
}

static void late() {
  plays_with(own_seat ? 1 : 3, 10, 0, 0, 0);
  CHECK(starts());
  if (!own_seat) {
    CHECK(until([] { return game.song_ms > 8000; }, 20, strikes));
    CHECK(game.seats[1].advanced_ms < 6200);
  }
  CHECK(until([] { return game.ending_active; }, 30, strikes));
  CHECK(game.seats[1].no_ending == !own_seat);
  if (!own_seat) CHECK(!round_now()->has_stats);
  shot("ending");
  CHECK(until([] { return game.screen == OTPV_SCREEN_RESULT && !game.cover; }));
  ends(true);
  to_the_room();
}

static void gone() {  // 2P's line is lost for good; both play on, and the room ends
  plays_with(3, 10, 0, 0, 0);
  CHECK(starts());
  ends(false);
  if (own_seat) CHECK(remote_outcome()->line != REMOTE_LINE_UP);
  else CHECK(remote_outcome()->partner_state == REMOTE_PARTNER_AWAY || remote_outcome()->partner_state == REMOTE_PARTNER_LEFT);
  CHECK(until([] { return own_seat ? remote_outcome()->line == REMOTE_LINE_LOST : remote_outcome()->partner_state == REMOTE_PARTNER_LEFT; }, 40));
  shot("lost");
  to_the_room();
  if (scores_sent() == 0) CHECK(until([] { return scores_sent() == 1; }, 10));
  one_score(0);
}

// What may go wrong with a song before it begins, one after another, and then nothing.
static bool given_up(const char* notice) {
  notices.clear();
  const bool out = until([] { return remote_play_on() != 0; }) && until(idle, 30) && until([&] { return has_notice(notice); }, 5);
  if (!out) for (const std::string& n : notices) printf("notice %s\n", n.c_str());
  return out && !remote_outcome() && !s_started && game.seats[0].opt_speed == 13;
}
static void loads() {
  plays_with(3, 10, 0, 0, 1);
  if (own_seat) {  // the files do not come
    std::lock_guard<std::mutex> lock(site_mutex);
    pages[CHART + "/resources"] = "{}";
  }
  CHECK(given_up("LOAD_FAILED") && site_logged.find("LOAD_FAILED: DOWNLOAD_FAILED") != std::string::npos);
  if (own_seat) site_has(NO_ONI, AUDIO);
  CHECK(given_up("LOAD_FAILED") && site_logged.find("LOAD_FAILED: CHART_LOAD_FAILED") != std::string::npos);
  if (own_seat) site_has(OTHER_SONG, AUDIO);
  CHECK(given_up("CHART_MISMATCH"));
  if (own_seat) site_has(SONG, AUDIO + "!");
  CHECK(given_up("AUDIO_MISMATCH"));
  // The start reaches 2P's game two and a half seconds after it came.
  if (own_seat) site_has(SONG, AUDIO);
  notices.clear();
  if (own_seat) {
    s_late = 2.5;
    CHECK(until([] { return remote_play_on() != 0; }) && until(idle) && !s_started && until([] { return has_notice("START_VOIDED"); }, 5));
    s_late = 0;
  } else {
    CHECK(until([] { return playing(); }) && until(idle) && until([] { return has_notice("START_VOIDED"); }, 5));
    s_started = 0;
  }
  CHECK(!s_saved);
  CHECK(starts());
  ends(true);
  to_the_room();
}

static std::string read_all(const std::string& path) {
  std::string out;
  FILE* f = fopen(path.c_str(), "rb");
  if (!f) printf("no %s\n", path.c_str()), exit(2);
  char some[65536];
  for (size_t n; (n = fread(some, 1, sizeof some, f)) > 0;) out.append(some, n);
  fclose(f);
  return out;
}
static void partner() {
  for (;;) {
    s_started = 0;
    if (!until([] { return playing() || (idle() && remote_look()->status == REMOTE_OUT); }, 300) || !playing()) break;
    printf("zero %d %.6f\n", round_now()->round, wall() - grpc_now() + s_zero);
    ends(true);
    to_the_room();
  }
}

// ----------------------------------------------------------------

static std::string s_server;
int main(int argc, char** argv) {
  setvbuf(stdout, nullptr, _IOLBF, BUFSIZ);
  if (argc == 3) {
    FILE* f = fopen(argv[2], "w");
    return !f || fputs(chart_json().c_str(), f) < 0 || fclose(f);
  }
  if (argc < 7) return 2;
  alarm(argc > 8 ? 590 : 280);
  s_plan = argv[1], own_seat = atoi(argv[2]) - 1, s_server = argv[4];
  const std::string dir = argv[5], assets = argv[6];
  s_shots = getenv("OTPV_SHOTS") ? getenv("OTPV_SHOTS") : "";
  lang_choose(LANG_ZH);
  skin_set_root((assets + "/skin").c_str());
  stage_set_root((assets + "/stage").c_str());
  static const char* const FACES[3] = {"ui.ttf", "title.ttf", "zh.ttf"};
  for (int i = 0; i < 3; ++i) gfx_font_load(i, (assets + "/fonts/" + FACES[i]).c_str());
  ui_font_load_table((assets + "/fonts/faces.bin").c_str());
  std::string tja = SONG, audio = AUDIO;
  if (argc > 8) {
    const std::string song = argv[7];
    s_chart = read_all(song + "/chart.json"), tja = read_all(song + "/song.tja"), audio = read_all(song + "/song.ogg");
    ID = s_chart.substr(s_chart.find("\"id\":\"") + 6, 32), CHART = SITE + "/api/v2/sources/fanmade/charts/" + ID;
    plays_with(atoi(argv[8]), 10, 0, 0, 1);
  }
  site_opens(s_plan != "leaves");
  site_has(tja, audio);
  mkdir((dir + "/online").c_str(), 0755);
  if (!online_start((dir + "/online").c_str(), "", "", "device secret")) return 2;
  trades_answer(200, "1");
  CHECK(sign_in(own_seat ? "katsu" : "don"));
  site_answers(200, "{\"url\":\"" + s_server + "\",\"protocol\":1}");
  CHECK(wait_until([] { return online_connected() != 0; }));
  mkdir((dir + "/songs").c_str(), 0755);
  FILE* f = fopen((dir + "/songs/local.tja").c_str(), "w");
  fputs("TITLE:Local\nBPM:120\nCOURSE:Oni\nLEVEL:1\n#START\n1111,\n#END\n", f), fclose(f);
  const OtpvCallbacks cb = {on_action, nullptr};
  game_init(&game, (dir + "/songs").c_str(), nullptr, nullptr, cb);
  game.screen = OTPV_SCREEN_SELECT, game.cover = 0;
  player.song = ID.c_str();
  player.asked = player.ready = -1;
  s_before = grpc_now();
  // 1P sits down first.
  if (own_seat && argc < 8) sleep(1);
  CHECK(remote_join(argv[3]) && until([] { return remote_look()->status != REMOTE_CONNECTING; }, 10) && remote_look()->seat == own_seat);
  if (s_plan == "songs") songs();
  else if (s_plan == "cut") cut();
  else if (s_plan == "leaves") leaves();
  else if (s_plan == "voided") voided();
  else if (s_plan == "late") late();
  else if (s_plan == "gone") gone();
  else if (s_plan == "loads") loads();
  else if (s_plan == "partner" && argc > 8) partner();
  else return 2;
  // The other may still be at its result, and hears of this one's going there.
  for (const double by = grpc_now() + 3; grpc_now() < by;) frame();
  remote_stop();
  game_fini(&game);
  online_stop();
  printf("%d checks, %d failed\n", checks, failures);
  if (failures) printf("%s", site_logged.c_str());
  return failures != 0;
}
