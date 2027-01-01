// A ghost battle from Entry to the list again, signed in, against a site that lives in this file: the lists, the plays, a
// recording, the song's files, and what of it all is sent back. Every play, name and song here is made up.
//
//   ghost_flow_test <empty folder> [<skin> <fonts> <stage>]     with these it draws too, in OTPV_LANG ("en", "ja")
// Upstream: Tests' GhostBattleFlowTests.cs.
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "../src/don3d.h"
#include "../src/game.h"
#include "../src/net.h"
#include "../src/online.h"
#include "../src/online_replays.h"
#include "../src/ui_font.h"
extern "C" {
#include "../src/ghost_select.c"
#include "../src/text.h"
void gfx_soft_clear(uint32_t color);
int gfx_soft_save_png(const char* path);
void stage_set_root(const char* root);
}

static int checks, failures;
#define CHECK(c)                                                     \
  do {                                                               \
    ++checks;                                                        \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } \
  } while (0)

// ---------------------------------------------------------------- the site
static std::mutex site_mutex;
static std::map<std::string, std::string> pages, files;
static std::vector<std::string> sent, votes;  // the scores that were handed in, as they came
static const std::string ACCOUNT(64, 'a'), SESSION(64, 'b'), SITE = "https://net.ourtaiko.org", SOURCE = SITE + "/api/v2/sources/fanmade/";
static const std::string LISTED(32, '1'), AWAY(32, '7');  // one that is in the lists, and one that is in none

bool net_start(const std::string&) { return true; }
void net_stop() {}
void net_log(const char*) {}
NetClient::NetClient() : handle_(nullptr) {}
NetClient::~NetClient() { (void)handle_; }

NetReply NetClient::send(const NetRequest& r, const std::atomic<bool>& cancel) {
  NetReply out;
  if (cancel) return out;
  std::lock_guard<std::mutex> lock(site_mutex);
  const std::string user = "\"user\":{\"id\":\"0123456789abcdef0123456789abcdef\",\"username\":\"tester\",\"nickname\":\"Tester\",\"avatarUrl\":null}";
  out.status = 200;
  if (r.url == "https://sso.ourtaiko.org/api/v1/game/account/device") {
    out.body = "{\"deviceCode\":\"" + std::string(64, '5') + "\",\"userCode\":\"ABCD2345\",\"expiresIn\":300,\"interval\":1}";
  } else if (r.url == "https://sso.ourtaiko.org/api/v1/game/account/device/token") {
    out.body = "{\"token\":\"" + ACCOUNT + "\"," + user + "}";
  } else if (r.url == "https://sso.ourtaiko.org/api/v1/game/tokens") {
    out.body = "{\"accessToken\":\"" + SESSION + "\"," + user + "}";
  } else if (r.url == SOURCE + "game/scores") {
    sent.push_back(r.body);
    out.body = "{\"id\":\"mine\",\"songId\":\"" + LISTED + "\",\"course\":\"Oni\",\"side\":\"p1\",\"score\":1,\"good\":0,\"ok\":0,\"bad\":4,\"drumroll\":0,\"max_combo\":0,"
               "\"ClearStatus\":0,\"isLatest\":true}";
  } else if (r.url.find("/game/charts/") != std::string::npos) {
    if (r.method == "PUT") votes.push_back(r.body);
    out.body = r.method == "PUT" ? r.body : "{\"myVote\":0}";
  } else if (pages.count(r.url)) {
    out.body = pages[r.url];
  } else if (files.count(r.url)) {
    out.body = files[r.url];
  } else {
    out.status = 404;
    out.body = "{}";
  }
  if (r.sink && out.status == 200) {
    r.sink(out.body.data(), out.body.size());
    out.body.clear();
  }
  return out;
}
static int sent_so_far() {
  std::lock_guard<std::mutex> lock(site_mutex);
  return (int)sent.size();
}
static std::string last_sent() {
  std::lock_guard<std::mutex> lock(site_mutex);
  return sent.empty() ? "" : sent.back();
}

static std::string sha(const std::string& data) {
  NetHash h;
  h.add(data.data(), data.size());
  std::string out;
  char two[3];
  for (unsigned char c : h.digest()) snprintf(two, sizeof two, "%02x", c), out += two;
  return out;
}
static std::string resource(const char* extension, const std::string& data, const char* type) {
  const std::string path = "fanmade/" + sha(data) + extension;
  files["https://mirror.example/" + path] = data;
  return "{\"path\":\"" + path + "\",\"sha256\":\"" + sha(data) + "\",\"size\":" + std::to_string(data.size()) + ",\"contentType\":\"" + type + "\"}";
}
static std::string chart(const std::string& id, const char* title) {
  const std::string tja = std::string("TITLE:") + title + "\nBPM:240\nWAVE:x.ogg\nOFFSET:-1.5\nCOURSE:Oni\nLEVEL:7\n#START P1\n1010,\n2020,\n,\n#END\n#START P2\n3,\n1,\n#END\n";
  const std::string audio = std::string("audio of ") + title;
  const std::string json = "{\"id\":\"" + id + "\",\"title\":\"" + title + "\",\"subtitle\":\"\",\"bpm\":240,\"offset\":-1.5,\"demoStart\":0,\"audioHash\":\"" + sha(audio) +
      "\",\"categoryIds\":[\"pop\"],\"difficulties\":[{\"id\":2,\"chartHash\":\"v2:" + std::string(64, 'f') + "\",\"course\":\"Oni\",\"side\":\"p2\",\"level\":9},"
      "{\"id\":1,\"chartHash\":\"v2:" + std::string(64, 'e') + "\",\"course\":\"Oni\",\"side\":\"p1\",\"level\":7}]}";
  pages[SOURCE + "charts/" + id + "?by=id"] = json;
  pages[SOURCE + "charts/" + id + "/resources"] = "{\"chartId\":\"" + id + "\",\"resources\":{\"tja\":" + resource(".tja", tja, "text/plain") + ",\"audio\":" + resource(".ogg", audio, "audio/ogg") + "}}";
  return json;
}
static std::string row(const char* id, const std::string& song, const char* title, const char* name, const char* side, int good, int ok) {
  return std::string("{\"id\":\"") + id + "\",\"userId\":\"nobody\",\"songId\":\"" + song + "\",\"course\":\"Oni\",\"side\":\"" + side + "\",\"title\":\"" + title +
         "\",\"subtitle\":\"\",\"nickname\":\"" + name + "\",\"difficultyId\":1,\"score\":875000,\"level\":7,\"good\":" + std::to_string(good) + ",\"ok\":" + std::to_string(ok) +
         ",\"bad\":0,\"max_combo\":" + std::to_string(good + ok) + ",\"ClearStatus\":2,\"isLatest\":true,\"submittedAt\":\"2026-07-01T12:00:00.000Z\"}";
}
static void build_site() {
  const std::string listed = chart(LISTED, "Listed");
  chart(AWAY, "Away");
  pages[SITE + "/api/v2/game/sources?parts=catalog,dans"] = "{\"sources\":[{\"id\":\"fanmade\",\"name\":\"Fanmade\",\"catalog\":{\"categories\":[{\"id\":\"pop\",\"title\":\"Pop\",\"titleTranslations\":{},"
      "\"genre\":\"J-POP\",\"scenePreset\":\"MIKU\"}],\"charts\":[" + listed + "],\"playlists\":[],\"genreFrame\":10,\"danVersion\":1}}]}";
  pages[SITE + "/api/v2/game/sources?parts=scores,playlists"] = "{\"sources\":[{\"id\":\"fanmade\",\"playlists\":null,\"scores\":{\"scores\":[{\"id\":\"s\",\"songId\":\"" + LISTED +
      "\",\"course\":\"Oni\",\"side\":\"p2\",\"good\":1,\"ok\":0,\"bad\":0,\"drumroll\":0,\"max_combo\":1,\"score\":1234,\"ClearStatus\":1,\"isLatest\":true}]}}]}";
  pages[SITE + "/api/v2/distribution/source"] = "{\"baseUrl\":\"https://mirror.example/\"}";
  // a play of one side of a listed song, one of the other, and one of a song that is in no list
  const std::string rows[3] = {row("first", LISTED, "Listed", "Rival", "p1", 3, 1), row("other", LISTED, "Listed", "", "p2", 2, 0), row("away", AWAY, "Away", "Rival", "p1", 3, 1)};
  const std::string list = "{\"items\":[" + rows[0] + "," + rows[1] + "," + rows[2] + "],\"total\":3,\"pageSize\":20,\"page\":1}";
  pages[SOURCE + "replays?page=1&sort=recent"] = list;
  pages[SOURCE + "replays?page=1&sort=recent&categoryId=pop"] = list;
  const std::string head = ",\"replay\":{\"version\":2,\"audio_offset_ms\":-40,\"visual_offset_ms\":9,\"inputs\":[", tail = "],\"options\":{\"speed\":15,\"inverse\":";
  const std::string of_first = "[1500,1],[2004,2],[2503,0],[3055,3]", of_other = "[1500,1],[2500,1]";
  pages[SOURCE + "scores/first/replay"] = "{\"score\":" + rows[0] + head + of_first + tail + "false,\"display\":true,\"random\":0,\"flipped\":[]}}}";
  pages[SOURCE + "scores/other/replay"] = "{\"score\":" + rows[1] + head + of_other + tail + "false,\"display\":false,\"random\":0,\"flipped\":[]}}}";
  pages[SOURCE + "scores/away/replay"] = "{\"score\":" + rows[2] + head + of_first + tail + "false,\"display\":false,\"random\":0,\"flipped\":[]}}}";
}

// ---------------------------------------------------------------- the game
static OtpvGame game;
static int s_draws, s_saved;
static std::string s_dir, s_lang = "zh";
static int act(void*, OtpvActionType a, const char*, double, OtpvSongEntry*, int, int, int, int) {
  s_saved += a == OTPV_ACT_SAVE_SCORE;
  return 0;
}
static void draw() {
  if (!s_draws) return;
  skin_frame();
  gfx_soft_clear(0xFF000000);
  text_frame();
  game_prepare(&game);
  game_render(&game);
}
static void frame(uint32_t pressed = 0) { game_update(&game, 1.f / 60, 0, 0, pressed); }
static void press(uint32_t button) { frame(button), frame(); }
static void shot(const char* name) {
  if (!s_draws) return;
  draw(), draw(), draw();
  gfx_soft_save_png((s_dir + "/" + name + "_" + s_lang + ".png").c_str());
}
template <class F>
static bool wait_until(F done, int ms = 20000) {
  for (int i = 0; i < ms; ++i) {
    if (done()) return true;
    frame();
    usleep(500);
  }
  return false;
}
static std::string focus() { return s && s->focus >= 0 ? s->controls[s->focus].key : ""; }
static int login_state() {
  OnlineLogin l;
  online_login_state(&l);
  return l.state;
}
static void to_focus(const char* key, uint32_t way = OTPV_BTN_DOWN, uint32_t back = OTPV_BTN_UP) {
  for (int i = 0; i < 12 && focus() != key; ++i) press(way);
  for (int i = 0; i < 12 && focus() != key; ++i) press(back);
  CHECK(focus() == key);
}
static bool list_here() { return s && !s->ask && s->view == VIEW_PLAYS && open_category()->count == 3; }

static void sign_in_and_enter() {
  while (game.cover) frame();
  for (int i = 0; i < 60; ++i) frame();
  press(OTPV_BTN_CIRCLE);
  CHECK(game.login.open);
  press(OTPV_BTN_CIRCLE);  // who is signed in already
  CHECK(wait_until([] { return game.entry_joined != 0; }) && !strcmp(game.player_name, "Tester"));
  for (int i = 0; i < 120; ++i) frame();
  while (game.entry_boards[game.entry_focus] != ENTRY_GHOST) {
    press(OTPV_BTN_DOWN);
    for (int i = 0; i < 30; ++i) frame();
  }
  shot("flow_entry");
  press(OTPV_BTN_CIRCLE);
  CHECK(wait_until([] { return game.screen == OTPV_SCREEN_GHOST_SELECT && !game.cover; }));
}

struct Battle { const char *play, *title, *name; int good, ok, notes, side; const std::string song; };
static void into_battle(const Battle& b) {
  to_focus((std::string("play:") + b.play).c_str());
  press(OTPV_BTN_CIRCLE);
  CHECK(wait_until([] { return game.screen == OTPV_SCREEN_LOADING; }));
  CHECK(s != nullptr);  // under the curtain
  for (int i = 0; i < 18; ++i) frame(), usleep(3000);
  shot("flow_closing");
  CHECK(wait_until([] { return game.screen == OTPV_SCREEN_PLAY && game.song_running; }) && !s);
  CHECK(game.seats[0].chart.note_count == b.notes && game.seats[1].chart.note_count == b.notes);
  CHECK(game.seats[0].opt_speed == 15 && game.seats[1].opt_speed == 15);
}
static void play_through(const char* name) {
  const OtpvSeat* const theirs = &game.seats[1];
  while (game.screen == OTPV_SCREEN_PLAY && !(theirs->good + theirs->ok)) frame();
  for (int i = 0; i < 8; ++i) frame();
  shot((std::string("flow_play_") + name).c_str());
  CHECK(wait_until([] { return game.screen == OTPV_SCREEN_RESULT && !game.cover; }, 60000));
}

static void battle(const Battle& b) {
  printf("%s\n", b.play);
  const int before = sent_so_far(), saved = s_saved, voted = (int)votes.size();
  into_battle(b);
  play_through(b.play);
  const OtpvSeat *mine = &game.seats[0], *theirs = &game.seats[1];
  CHECK(theirs->good == b.good && theirs->ok == b.ok && theirs->bad == 0 && theirs->max_combo == b.good + b.ok);  // the server's numbers
  CHECK(mine->good + mine->ok == 0 && mine->bad == b.notes);
  CHECK(wait_until([&] { return sent_so_far() > before; }));
  for (int i = 0; i < 200; ++i) frame(), usleep(500);
  CHECK(sent_so_far() == before + 1 && s_saved == saved);  // an account's bests are the server's
  const std::string body = last_sent();
  char start[160];
  snprintf(start, sizeof start, "{\"difficultyId\":%d,\"good\":0,\"ok\":0,\"bad\":%d,", b.side, b.notes);
  CHECK(!body.compare(0, strlen(start), start) && body.find("\"speed\":15") != std::string::npos && body.find("\"inputs\":[]") != std::string::npos && body.find("match") == std::string::npos);
  CHECK(wait_until([] { return online_my_vote() == 0; }));
  for (int i = 0; i < 60 && game.res_ms < 1500; ++i) frame();
  press(OTPV_BTN_CIRCLE);
  CHECK(mine->res_seq.message_done && theirs->res_seq.message_done);
  for (int i = 0; i < 60; ++i) frame();
  shot((std::string("flow_result_") + b.play).c_str());
  press(OTPV_BTN_CIRCLE);
  CHECK(game.rating.open);  // a record on a chart without the player's vote
  shot("flow_rating");
  for (int i = 0; i < 40; ++i) frame();
  press(OTPV_BTN_CROSS);
  CHECK(wait_until([] { return game.screen == OTPV_SCREEN_GHOST_SELECT && !game.cover; }));
  CHECK((int)votes.size() == voted);
  CHECK(s->view == VIEW_RESULT && !strcmp(s->outcome.title, b.title) && !strcmp(s->outcome.player_name, "Tester") && !strcmp(s->outcome.ghost_name, b.name));
  CHECK(s->outcome.player.score == mine->score && s->outcome.ghost.good == b.good && s->outcome.ghost.ok == b.ok && s->outcome.ghost.crown == (b.ok ? 2 : 3) && !s->outcome.player.crown);
  shot((std::string("flow_outcome_") + b.play).c_str());
  press(OTPV_BTN_CIRCLE);
  CHECK(wait_until(list_here) && focus() == std::string("play:") + b.play);
}

static void given_up() {
  printf("given up\n");
  const int before = sent_so_far();
  into_battle({"first", "Listed", "Rival", 3, 1, 4, 1, LISTED});
  while (game.song_ms < 700) frame();
  press(OTPV_BTN_START);
  for (int i = 0; i < 60; ++i) frame();
  CHECK(game.paused);
  shot("flow_pause");
  while (game.pause.focus != PAUSE_BACK) press(OTPV_BTN_DOWN);
  press(OTPV_BTN_CIRCLE);
  CHECK(wait_until([] { return game.screen == OTPV_SCREEN_GHOST_SELECT && !game.cover; }));
  for (int i = 0; i < 200; ++i) frame(), usleep(500);
  CHECK(s->view == VIEW_SERVERS && !game.second && sent_so_far() == before);  // GhostSelectScene.TakeOutcome: only a result leads back to the play
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  setvbuf(stdout, nullptr, _IOLBF, BUFSIZ);
  s_dir = argv[1];
  if (const char* lang = getenv("OTPV_LANG")) s_lang = lang;
  lang_set(s_lang == "en" ? LANG_EN : s_lang == "ja" ? LANG_JA : LANG_ZH);
  if (argc > 4) {
    s_draws = 1;
    skin_set_root(argv[2]);
    don3d_set_root(argv[2]);
    stage_set_root(argv[4]);
    const std::string fonts = argv[3];
    gfx_font_load(GFX_FONT_UI, (fonts + "/ui.ttf").c_str());
    gfx_font_load(GFX_FONT_TITLE, (fonts + "/title.ttf").c_str());
    gfx_font_load(GFX_FONT_ZH, (fonts + "/zh.ttf").c_str());
    ui_font_load_table((fonts + "/faces.bin").c_str());
  }
  build_site();
  const std::string seed = s_dir + "/seed";
  mkdir(seed.c_str(), 0777);
  CHECK(online_start(s_dir.c_str(), seed.c_str(), "", "device secret"));
  const auto idle = [](int (*done)()) {
    for (int i = 0; i < 20000 && !done(); ++i) usleep(1000);
    return done() != 0;
  };
  CHECK(idle(online_connected));
  online_authorize();
  CHECK(idle([] { return (int)(login_state() == ONLINE_LOGIN_AUTHORIZED); }));
  online_sign_in(1);
  CHECK(idle([] { return (int)(login_state() == ONLINE_LOGIN_DONE); }) && idle(online_has_bests));
  const OtpvCallbacks cb = {act, nullptr};
  game_init(&game, nullptr, nullptr, nullptr, cb);
  sign_in_and_enter();
  CHECK(wait_until([] { return s->server_count == 1 && !s->ask && focus() == "server:1"; }));
  press(OTPV_BTN_CIRCLE);
  to_focus("category:pop", OTPV_BTN_RIGHT);
  press(OTPV_BTN_CIRCLE);
  CHECK(wait_until(list_here));
  shot("flow_plays");
  battle({"first", "Listed", "Rival", 3, 1, 4, 1, LISTED});
  battle({"other", "Listed", tr("幽灵"), 2, 0, 2, 2, LISTED});
  battle({"away", "Away", "Rival", 3, 1, 4, 1, AWAY});
  given_up();
  // Out of it: what follows is played as ever.
  press(OTPV_BTN_CROSS);
  CHECK(wait_until([] { return game.screen == OTPV_SCREEN_ENTRY && !game.cover; }) && !s);
  game_fini(&game);
  online_stop();
  printf("%d checks, %d failures\n%s\n", checks, failures, failures ? "FAILED" : "all ok");
  return failures != 0;
}
