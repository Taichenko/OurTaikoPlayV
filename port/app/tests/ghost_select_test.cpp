// ゴーストバトル's screen (ghost_select.c) by buttons and fingers, against a site that lives in this file: its lists,
// what each of them may answer, what is asked for a battle, and the two results. Every play and name in it is made up.
//
//   ghost_select_test <empty folder> [<skin> <fonts> <stage>]     with these it draws too, in OTPV_LANG ("en", "ja")
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "../src/game.h"
#include "../src/net.h"
#include "../src/online_replays.h"

// Every text of the screen, with its place, on the way to be drawn.
struct Said {
  std::string text;
  float left, right, y, size;
};
static std::vector<Said> said;
extern "C" {
#include "../src/draw.h"
#include "../src/hints.h"
#include "../src/text.h"
static void say_text(float cx, float cy, float size, uint32_t color, int outline, const char* text) {
  const float w = sel_text_width(size, text);
  said.push_back({text, cx - w / 2, cx + w / 2, cy, size});
  sel_text_c(cx, cy, size, color, outline, text);
}
static void say_hints(const Hint* hints, int n, float cx, float cy, uint32_t ink, float alpha) {
  float x = cx - hints_width(hints, n) / 2;
  for (int i = 0; i < n; ++i) {
    said.push_back({hints[i].text, x, x + hints_width(&hints[i], 1), cy, 28});
    x += hints_width(&hints[i], 1) + 40;
  }
  hints_line(hints, n, cx, cy, ink, alpha);
}
#define sel_text_c say_text
#define hints_line say_hints
#include "../src/ghost_select.c"
#undef hints_line
#undef sel_text_c
void gfx_soft_clear(uint32_t color);
int gfx_soft_save_png(const char* path);
long gfx_soft_bytes(void);
void stage_set_root(const char* root);
}
#include "../src/don3d.h"
#include "../src/ui_font.h"

static int checks, failures;
#define CHECK(c)                                                     \
  do {                                                               \
    ++checks;                                                        \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } \
  } while (0)

// ---------------------------------------------------------------- the site
struct Answer {
  int status;
  std::string body;
  const char* code = "NETWORK_ERROR";  // when the status is 0
};
static std::mutex site_mutex;
static std::map<std::string, Answer> pages;  // by the address after ".../sources/"
static std::vector<std::string> asked;
static std::atomic<bool> hang{false}, hanging{false};

bool net_start(const std::string&) { return true; }
void net_stop() {}
void net_log(const char*) {}
NetClient::NetClient() : handle_(nullptr) {}
NetClient::~NetClient() {}

static std::string id_of(int n) {
  char id[33];
  snprintf(id, sizeof id, "%032x", 0xabc000 + n);
  return id;
}
static std::string chart(int n, const char* title, const char* category, const char* side = "single") {
  return "{\"id\":\"" + id_of(n) + "\",\"title\":\"" + title + "\",\"subtitle\":\"\",\"categoryIds\":[" + category + "],\"difficulties\":[{\"id\":" + std::to_string(n) +
         ",\"course\":\"Oni\",\"side\":\"" + side + "\",\"level\":9}]}";
}
static std::string category(const char* id, const char* en, const char* ja, const char* zh) {
  return std::string("{\"id\":\"") + id + "\",\"title\":\"" + en + "\",\"genre\":\"\",\"titleTranslations\":{\"en\":\"" + en + "\",\"ja\":\"" + ja + "\",\"zh\":\"" + zh + "\"}}";
}
static std::string lists() {
  std::string many, charts;
  for (int i = 0; i < 13; ++i) {
    char id[8], name[16];
    snprintf(id, sizeof id, "c%d", i);
    snprintf(name, sizeof name, "Shelf %d", i);
    many += (i ? "," : "") + category(id, name, name, name);
    charts += (i ? "," : "") + chart(100 + i, name, ("\"" + std::string(id) + "\"").c_str());
  }
  return "{\"sources\":[{\"id\":\"fanmade\",\"name\":\"OurTaiko Fanmade\",\"catalog\":{\"categories\":[" + category("game", "Game", "ゲーム", "游戏") + "," +
         category("rhythm-game", "Rhythm Game", "音ゲー", "音游") + "," + category("pop", "Pop", "ポップス", "流行") + "," + category("bare", "Bare", "なし", "空") +
         "],\"charts\":[" + chart(1, "First", "\"game\"") + "," + chart(2, "Second", "\"rhythm-game\",\"pop\"") + "," + chart(3, "For two", "\"pop\"", "p1") +
         "],\"playlists\":[{\"id\":\"mine\",\"title\":\"A playlist\",\"genre\":\"\",\"chartIds\":[\"" + id_of(1) + "\"]}],\"genreFrame\":10,\"danVersion\":1}},"
         "{\"id\":\"official\",\"name\":\"OurTaiko Database\",\"catalog\":{\"categories\":[" + many + "],\"charts\":[" + charts + "],\"playlists\":[],\"genreFrame\":10,\"danVersion\":1}}]}";
}

NetReply NetClient::send(const NetRequest& r, const std::atomic<bool>& cancel) {
  NetReply out;
  if (cancel) return out;
  Answer a = {404, "{}"};
  const size_t after = r.url.find("/sources/");
  if (r.url.find("parts=catalog") != std::string::npos) {
    a = {200, lists()};
  } else if (after != std::string::npos) {
    const std::string what = r.url.substr(after + 9);
    {
      std::lock_guard<std::mutex> lock(site_mutex);
      asked.push_back(what);
    }
    while (hang && !cancel) hanging = true, usleep(500);
    hanging = false;
    if (cancel) return out;
    std::lock_guard<std::mutex> lock(site_mutex);
    const auto page = pages.find(what);
    if (page != pages.end()) a = page->second;
  }
  out.status = a.status;
  if (!a.status) return out.code = a.code, out.timed_out = !strcmp(a.code, "NETWORK_TIMEOUT"), out;
  if (r.sink) {
    if (a.status == 200) r.sink(a.body.data(), a.body.size());
  } else {
    out.body = a.body;
  }
  return out;
}
static void put(const std::string& what, const Answer& a) {
  std::lock_guard<std::mutex> lock(site_mutex);
  pages[what] = a;
}
static int times_asked(const std::string& what) {
  std::lock_guard<std::mutex> lock(site_mutex);
  int n = 0;
  for (const std::string& one : asked) n += one == what;
  return n;
}
static int asked_so_far() {
  std::lock_guard<std::mutex> lock(site_mutex);
  return (int)asked.size();
}

// A play of the site's.
struct Play {
  std::string id;
  int song = 1;
  std::string nickname = "Rival", title = "First", subtitle = "", side = "single", course = "Oni", at = "2026-07-01T12:00:00.000Z";
  long long score = 987650;
  int level = 9, good = 300, ok = 20, bad = 1, combo = 250;
};
static std::string row_of(const Play& p) {
  return "{\"id\":\"" + p.id + "\",\"userId\":\"nobody\",\"songId\":\"" + id_of(p.song) + "\",\"course\":\"" + p.course + "\",\"side\":\"" + p.side + "\",\"title\":\"" + p.title +
         "\",\"subtitle\":\"" + p.subtitle + "\",\"nickname\":\"" + p.nickname + "\",\"difficultyId\":1,\"score\":" + std::to_string(p.score) + ",\"level\":" + std::to_string(p.level) +
         ",\"good\":" + std::to_string(p.good) + ",\"ok\":" + std::to_string(p.ok) + ",\"bad\":" + std::to_string(p.bad) + ",\"max_combo\":" + std::to_string(p.combo) +
         ",\"ClearStatus\":1,\"isLatest\":true,\"submittedAt\":\"" + p.at + "\"}";
}
static std::string record_of(const Play& p) {
  return "{\"score\":" + row_of(p) + ",\"replay\":{\"version\":2,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":[[100.5,1],[190,3]],\"options\":{\"speed\":10,\"inverse\":false,"
         "\"display\":false,\"random\":0,\"flipped\":[]}}}";
}
static std::string address(const char* source, const char* category, int page) {
  return std::string(source) + "/replays?page=" + std::to_string(page) + "&sort=recent" + (*category ? std::string("&categoryId=") + category : "");
}
// `plays` as the server's pages of twenty.
static void put_plays(const char* source, const char* category, const std::vector<Play>& plays) {
  const int count = (int)plays.size();
  for (int page = 1; page == 1 || (page - 1) * 20 < count; ++page) {
    std::string rows;
    for (int i = (page - 1) * 20; i < page * 20 && i < count; ++i) rows += (rows.empty() ? "" : ",") + row_of(plays[(size_t)i]);
    put(address(source, category, page), {200, "{\"items\":[" + rows + "],\"total\":" + std::to_string(count) + ",\"pageSize\":20,\"page\":" + std::to_string(page) + "}"});
  }
}
static std::vector<Play> some(const char* prefix, int count) {
  std::vector<Play> plays;
  for (int i = 0; i < count; ++i) {
    Play p;
    p.id = prefix + std::to_string(i);
    p.score = 1000000 - i * 1230;
    p.nickname = "Player " + std::to_string(i);
    plays.push_back(p);
  }
  return plays;
}

// ---------------------------------------------------------------- the game
static OtpvGame game;
static int s_draws, s_moves, s_oks;
static std::string s_dir, s_lang;

static int act(void*, OtpvActionType a, const char*, double, OtpvSongEntry*, int, int, int, int) {
  s_moves += a == OTPV_ACT_SFX_MOVE;
  s_oks += a == OTPV_ACT_SFX_OK;
  return 0;
}
static void frame(uint32_t pressed = 0) { game_update(&game, 1.f / 60, 0, 0, pressed); }
static void press(uint32_t button) { frame(button), frame(); }
static void tap(int x, int y) {
  game_pointer(&game, OTPV_POINTER_DOWN, x, y);
  game_pointer(&game, OTPV_POINTER_UP, x, y);
  frame();
}
template <class F>
static bool wait_until(F done, int ms = 10000) {
  for (int i = 0; i < ms; ++i) {
    if (done()) return true;
    frame();
    usleep(1000);
  }
  return false;
}
static bool quiet() {  // everything asked was answered
  if (!s || s->ask) return false;
  for (int i = 0; i < s->server_count; ++i)
    for (int k = 0; k < s->servers[i].count; ++k)
      if (s->servers[i].categories[k].ask) return false;
  return s->server_count == 2;
}
static bool settle() { return wait_until(quiet); }
static std::string focus() { return s && s->focus >= 0 ? s->controls[s->focus].key : ""; }
static std::string plates() {
  std::string out;
  for (int i = 0; i < s->control_count; ++i)
    if (s->controls[i].enabled) out += (out.empty() ? "" : " ") + std::string(s->controls[i].key);
  return out;
}
static const Control* plate(const char* key) {
  const int i = control(key);
  static const Control none = {};
  return i < 0 ? &none : &s->controls[i];
}
static void tap_on(const char* key) { tap((int)plate(key)->x, (int)plate(key)->y); }

static void draw() {
  said.clear();
  gfx_soft_clear(0);
  text_frame();
  game_render(&game);
}
static bool says(const char* text) {
  draw();
  for (const Said& one : said)
    if (one.text == text) return true;
  return false;
}
static std::string status() {
  char text[256];
  return status_text(text);
}
// The picture of what stands here, when there is a skin to draw it with; nothing of it may lie over another or outside.
static void shot(const char* name) {
  if (!s_draws) return;
  draw();
  draw();
  const std::string path = s_dir + "/" + name + "_" + s_lang + ".png";
  gfx_soft_save_png(path.c_str());
  for (size_t i = 0; i < said.size(); ++i) {
    const Said& a = said[i];
    if (a.left < 0 || a.right > 1920) ++failures, printf("%s: outside: %s\n", name, a.text.c_str());
    for (size_t k = i + 1; k < said.size(); ++k) {
      const Said& b = said[k];
      if (fabsf(a.y - b.y) < (a.size + b.size) * 0.35f && a.left < b.right - 1 && b.left < a.right - 1)
        ++failures, printf("%s: over each other: %s / %s\n", name, a.text.c_str(), b.text.c_str());
    }
  }
  ++checks;
}

static void open_screen() {
  switch_scene(&game, OTPV_SCREEN_GHOST_SELECT);
  for (int i = 0; i < 600 && (game.screen != OTPV_SCREEN_GHOST_SELECT || game.cover); ++i) frame();
  CHECK(game.screen == OTPV_SCREEN_GHOST_SELECT && s && !game.cover);
}
static void to_entry() {
  for (int i = 0; i < 4 && !s->left; ++i) press(OTPV_BTN_CROSS);
  for (int i = 0; i < 600 && (game.screen != OTPV_SCREEN_ENTRY || game.cover); ++i) frame();
  CHECK(game.screen == OTPV_SCREEN_ENTRY && !s);
}
static void open_shelf(const char* server, const char* category) {
  while (s->view != VIEW_SERVERS) press(OTPV_BTN_CROSS);
  tap_on(server);
  tap_on(category);
  CHECK(s->view == VIEW_PLAYS);
}

// ---------------------------------------------------------------- nothing leads here
static void entry_has_none() {
  while (game.cover) frame();
  for (int i = 0; i < 60; ++i) frame();
  press(OTPV_BTN_CIRCLE);
  for (int i = 0; i < 120; ++i) frame();
  CHECK(game.entry_joined && game.entry_board_count == ENTRY_BOARDS - 2);  // and not the two that are not announced
}

// ---------------------------------------------------------------- before any server is there
static void without_servers(const char* dir) {
  open_screen();
  CHECK(plates() == "back" && focus() == "back");
  CHECK(status() == tr("连接中…"));
  shot("connecting");
  for (int i = 0; i < 60 * 11; ++i) frame();
  CHECK(status() == tr("没有在线的服务器，无法进行幽灵对战。"));
  shot("no_server");
  // One comes while the screen says so.
  hang = true;
  CHECK(online_start(dir, nullptr, "", "secret"));
  CHECK(wait_until([] { return s->server_count == 2; }));
  CHECK(status().empty() && s->servers[0].number == 1 && s->servers[1].number == 2);
  CHECK(says(tr("加载中…")));
  shot("servers_loading");
  hang = false;
  CHECK(settle());
}

// ---------------------------------------------------------------- servers and categories
static void servers_and_categories() {
  CHECK(plates() == "server:1 server:2 back" && focus() == "server:1");
  char count[64];
  snprintf(count, sizeof count, tr("%d 条"), 45);
  CHECK(says("OurTaiko Fanmade") && says("OurTaiko Database") && says(count));
  shot("servers");
  const int moves = s_moves, oks = s_oks;
  press(OTPV_BTN_RIGHT);
  CHECK(focus() == "server:2");
  press(OTPV_BTN_DOWN);
  CHECK(focus() == "back");
  press(OTPV_BTN_UP);  // to where it came from
  CHECK(focus() == "server:2" && s_moves == moves + 3);
  for (uint32_t nothing : {OTPV_BTN_RIGHT, OTPV_BTN_UP, OTPV_BTN_L, OTPV_BTN_R}) press(nothing);
  CHECK(focus() == "server:2" && s_moves == moves + 3 && s_oks == oks);
  press(OTPV_BTN_LEFT);
  CHECK(focus() == "server:1" && !says(tr("翻页")));
  press(OTPV_BTN_CIRCLE);
  CHECK(s->view == VIEW_CATEGORIES && s_oks == oks + 1);
  // The catalog's, in its order: no playlist, and none without a song in it.
  CHECK(plates() == "category: category:game category:rhythm-game category:pop back" && focus() == "category:");
  CHECK(says(tr("全部")) && says(TRC("board", "返回")));
  CHECK(!strcmp(s->servers[0].categories[1].title, lang_now() == LANG_EN ? "Game" : lang_now() == LANG_JA ? "ゲーム" : "游戏"));
  shot("categories");
  press(OTPV_BTN_CROSS);
  CHECK(s->view == VIEW_SERVERS && focus() == "server:1");
  tap_on("server:2");
  CHECK(s->view == VIEW_CATEGORIES && s->control_count == 15);  // thirteen, all of them, the way back
  shot("categories_many");
  for (int i = 0; i < s->control_count; ++i)
    for (int k = 0; k < i; ++k) {
      const Control *a = &s->controls[i], *b = &s->controls[k];
      CHECK(fabsf(a->x - b->x) >= (a->w + b->w) / 2 || fabsf(a->y - b->y) >= (a->h + b->h) / 2);
    }
  press(OTPV_BTN_CROSS);
}

// ---------------------------------------------------------------- plays, five at a time
static void paging() {
  put_plays("fanmade", "game", some("g", 45));
  tap_on("server:1");
  tap_on("category:game");
  CHECK(status() == tr("加载中…") && plates() == "back");
  shot("plays_loading");
  CHECK(settle());
  CHECK(plates() == "play:g0 play:g1 play:g2 play:g3 play:g4 back next" && focus() == "play:g0" && status().empty());
  shot("plays");
  const auto page = [](int n) { return times_asked(address("fanmade", "game", n)); };
  CHECK(page(1) == 1 && !page(2));
  CHECK(says("1 / 9") && says(tr("翻页")));  // of all there are, not of those that are here
  tap_on("next");
  CHECK(focus() == "next" && !page(2) && plates().find("back prev next") != std::string::npos);
  tap_on("next");  // two pages before the end of what is here
  CHECK(focus() == "next" && open_category()->page == 2 && settle() && page(2) == 1 && s->servers[0].categories[1].count == 40);
  tap_on("prev");
  tap_on("next");
  CHECK(page(2) == 1 && !page(3));  // once
  for (int i = 0; i < 6; ++i) {
    tap_on("next");
    CHECK(settle());
  }
  CHECK(page(3) == 1 && !page(4) && s->servers[0].categories[1].page == 8);
  CHECK(plates() == "play:g40 play:g41 play:g42 play:g43 play:g44 back prev");  // the last one
  CHECK(says("9 / 9"));
  shot("plays_last_page");
  CHECK(focus() == "prev");  // the other one can no longer be pressed
  press(OTPV_BTN_CIRCLE);
  CHECK(focus() == "prev" && open_category()->page == 7);
  press(OTPV_BTN_UP);
  CHECK(focus() == "play:g39");
  press(OTPV_BTN_UP);
  press(OTPV_BTN_UP);
  CHECK(focus() == "play:g37");
  // Kept while the category is left, and not asked for again.
  press(OTPV_BTN_CROSS);
  CHECK(focus() == "category:game");
  char count[64];
  snprintf(count, sizeof count, tr("%d 条"), 45);
  CHECK(says(count));
  tap_on("category:game");
  CHECK(focus() == "play:g35" && page(1) == 1 && s->servers[0].categories[1].count == 45);

  // Plays that came meanwhile push the server's pages on: what is listed already is not listed twice.
  put_plays("fanmade", "pop", some("m", 30));
  press(OTPV_BTN_CROSS);
  tap_on("category:pop");
  CHECK(settle());
  std::vector<Play> moved = some("new", 3);
  for (const Play& p : some("m", 30)) moved.push_back(p);
  put_plays("fanmade", "pop", moved);
  tap_on("next");
  tap_on("next");
  CHECK(settle() && open_category()->count == 30 && open_category()->total == 30);
  for (int i = 0; i < 30; ++i) CHECK("m" + std::to_string(i) == open_category()->rows[i].of.score_id);

  // A later page that fails says why, and comes with the next move there.
  put_plays("fanmade", "rhythm-game", some("r", 25));
  const Answer good = pages[address("fanmade", "rhythm-game", 2)];
  put(address("fanmade", "rhythm-game", 2), {0, "", "NETWORK_TIMEOUT"});
  press(OTPV_BTN_CROSS);
  tap_on("category:rhythm-game");
  CHECK(settle());
  tap_on("next");
  tap_on("next");
  CHECK(settle() && status() == "NETWORK_TIMEOUT" && open_category()->count == 20);
  shot("page_timeout");
  put(address("fanmade", "rhythm-game", 2), good);
  tap_on("next");
  CHECK(settle() && status().empty() && open_category()->count == 25);
}

// ---------------------------------------------------------------- what comes too late
static void given_up() {
  put_plays("official", "c1", some("a", 3));
  put_plays("official", "c2", some("b", 2));
  hang = true;
  open_shelf("server:2", "category:c1");
  CHECK(wait_until([] { return hanging.load(); }));
  press(OTPV_BTN_CROSS);  // at once
  CHECK(s->view == VIEW_CATEGORIES && !s->servers[1].categories[2].ask && !s->servers[1].categories[2].started);
  tap_on("category:c2");
  const int waited = asked_so_far();
  hang = false;
  CHECK(settle() && open_category()->count == 2 && !s->servers[1].categories[2].count);
  CHECK(asked_so_far() <= waited + 1);
  press(OTPV_BTN_CROSS);
  tap_on("category:c1");  // anew
  CHECK(settle() && open_category()->count == 3 && times_asked(address("official", "c1", 1)) == 2);

  // In and out faster than anything answers, in any state of the questions.
  for (int i = 0; i < 60; ++i) {
    put_plays("official", ("c" + std::to_string(3 + i % 8)).c_str(), some("x", 4));
    press(OTPV_BTN_CROSS);
    if (s->view == VIEW_SERVERS) tap_on("server:2");
    tap_on(("category:c" + std::to_string(3 + i % 8)).c_str());
    usleep((useconds_t)(i % 5 * 300));
  }
  CHECK(settle() && status().empty() && open_category()->count == 4);

  // The screen is left with a question out: nothing of it comes back to the next one.
  put_plays("official", "c12", some("late", 9));
  hang = true;
  open_shelf("server:2", "category:c12");
  CHECK(wait_until([] { return hanging.load(); }));
  to_entry();
  hang = false;
  usleep(20000);
  open_screen();
  CHECK(settle() && s->view == VIEW_SERVERS && !s->servers[1].categories[13].count);
}

// ---------------------------------------------------------------- what the lists may say
static void messages() {
  struct Case { const char *name; Answer answer; std::string says; };
  const Case CASES[] = {
      {"empty", {200, "{\"items\":[],\"total\":0,\"pageSize\":20}"}, tr("该分类还没有游玩记录。")},
      {"no_list", {404, "{}"}, tr("没有回放列表")},
      {"timeout", {0, "", "NETWORK_TIMEOUT"}, "NETWORK_TIMEOUT"},
      {"broken", {500, "<html>"}, "HTTP_500"},
      {"not_json", {200, "nonsense"}, "API_JSON_INVALID"},
  };
  for (const Case& c : CASES) {
    put(address("fanmade", "pop", 1), c.answer);
    to_entry();
    open_screen();
    CHECK(settle());
    open_shelf("server:1", "category:pop");
    CHECK(settle() && status() == c.says && plates() == "back" && focus() == "back");
    CHECK(says(c.says.c_str()));
    shot(c.name);
  }
  // Asked again once the player comes back to it.
  put_plays("fanmade", "pop", some("p", 2));
  const int before = times_asked(address("fanmade", "pop", 1));
  for (int i = 0; i < 60; ++i) frame();
  CHECK(times_asked(address("fanmade", "pop", 1)) == before);
  press(OTPV_BTN_CROSS);
  tap_on("category:pop");
  CHECK(settle() && status().empty() && open_category()->count == 2);

  // A field that is not there is the server's mistake, as upstream has it; one that is empty is shown as well as it can be.
  std::string lacking = row_of(some("l", 1)[0]);
  lacking.replace(lacking.find("\"nickname\""), 10, "\"nick\"");
  put(address("fanmade", "rhythm-game", 1), {200, "{\"items\":[" + lacking + "],\"total\":1,\"pageSize\":20}"});
  open_shelf("server:1", "category:rhythm-game");
  CHECK(settle() && status() == "API_STRING_INVALID" && !open_category()->count);
  Play bare = some("e", 1)[0];
  bare.nickname = bare.title = "";
  bare.at = "yesterday";
  bare.level = 0;
  put_plays("fanmade", "rhythm-game", {bare});
  press(OTPV_BTN_CROSS);
  tap_on("category:rhythm-game");
  CHECK(settle() && open_category()->count == 1 && !open_category()->rows[0].day[0] && says(tr("玩家")));
  shot("row_empty");

  // A server that is not to be reached, and one without a play.
  put(address("fanmade", "", 1), {0, "", "NETWORK_CONNECT_ERROR"});
  put_plays("official", "", {});
  to_entry();
  open_screen();
  CHECK(settle() && says(tr("离线")));
  shot("servers_offline");
  open_shelf("server:2", "category:");
  CHECK(status() == tr("该服务器还没有任何游玩记录。"));
  shot("server_empty");
  put_plays("fanmade", "", some("f", 45));
  open_shelf("server:1", "category:");
  CHECK(settle() && status().empty() && open_category()->count == 20);

  // The connection of the game itself is gone.
  open_shelf("server:1", "category:game");
  CHECK(settle());
  snprintf(open_category()->error, sizeof open_category()->error, "SERVER_NOT_CONNECTED");
  CHECK(status() == tr("离线"));
  open_category()->error[0] = 0;
}

// ---------------------------------------------------------------- fingers
static void fingers() {
  open_shelf("server:1", "category:game");
  CHECK(settle());
  const Control row = *plate("play:g2"), next = *plate("next"), prev = s->controls[6];
  CHECK(!strcmp(prev.key, "prev") && !prev.enabled);
  tap((int)prev.x, (int)prev.y);  // dim
  CHECK(open_category()->page == 0 && focus() == "play:g0");
  tap((int)(next.x + next.w / 2 + 2), (int)next.y);  // beside it
  tap(960, 60);
  CHECK(open_category()->page == 0);
  tap((int)(next.x + next.w / 2 - 2), (int)(next.y - next.h / 2 + 2));  // its corner
  CHECK(open_category()->page == 1);
  tap_on("prev");
  put("fanmade/scores/g2/replay", {404, "{}"});
  tap((int)(row.x - row.w / 2 + 3), (int)(row.y + row.h / 2 - 3));
  CHECK(s->starting && !strcmp(s->picked.score_id, "g2"));
  CHECK(settle() && focus() == "play:g2");
  press(OTPV_BTN_DOWN);  // on from what was touched
  CHECK(focus() == "play:g3");
  tap_on("next");
  press(OTPV_BTN_LEFT);
  CHECK(focus() == "prev" && open_category()->page == 1);
  press(OTPV_BTN_LEFT);
  CHECK(focus() == "back");
  press(OTPV_BTN_UP);
  CHECK(focus() == "play:g9");
  tap_on("back");
  CHECK(s->view == VIEW_CATEGORIES);
}

// ---------------------------------------------------------------- the directional buttons, by where things are
static const uint32_t WAYS[4] = {OTPV_BTN_LEFT, OTPV_BTN_RIGHT, OTPV_BTN_UP, OTPV_BTN_DOWN};
static const int WAY[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};

static void put_focus(const std::string& key) {
  context_now(s->context);
  focus_key(key.c_str());
  lay_out();
}

// From every control each way: only to one that is there, that way and with none before it, or nowhere when there is
// none; and all of them can be reached.
static void walk(const char* what, int number) {
  std::vector<std::string> all;
  std::string wrong;
  frame();
  for (int i = 0; i < s->control_count; ++i)
    if (s->controls[i].enabled) all.push_back(s->controls[i].key);
  for (const std::string& from : all) {
    std::vector<std::string> reached = {from};
    for (size_t at = 0; at < reached.size(); ++at)
      for (int way = 0; way < 4; ++way) {
        put_focus(reached[at]);
        const Control here = s->controls[s->focus];
        const int moves = s_moves;
        press(WAYS[way]);
        const std::string to = focus();
        const Control there = *plate(to.c_str());
        const auto past = [&](const Control& c) {  // how far that way; for a side, in the row alone
          if (WAY[way][0]) return fabsf(c.y - here.y) < 1 ? (c.x - here.x) * (float)WAY[way][0] : 0.f;
          return (c.y - here.y) * (float)WAY[way][1];
        };
        float nearest = 1e9f;
        for (int i = 0; i < s->control_count; ++i)
          if (s->controls[i].enabled && past(s->controls[i]) > 0) nearest = fminf(nearest, past(s->controls[i]));
        if (to == reached[at] ? nearest < 1e9f || s_moves != moves : past(there) != nearest || s_moves != moves + 1)
          wrong += " " + reached[at] + "-" + std::to_string(way) + "-" + to;
        bool known = false;
        for (const std::string& one : reached) known |= one == to;
        if (!known) reached.push_back(to);
      }
    if (reached.size() != all.size()) wrong += " only " + std::to_string(reached.size()) + " from " + from;
  }
  ++checks;
  if (!wrong.empty()) ++failures, printf("%s of %d:%s\n", what, number, wrong.substr(0, 300).c_str());
}

static void directions() {
  while (s->view != VIEW_SERVERS) press(OTPV_BTN_CROSS);
  CHECK(settle());
  s->check_at = 1e18;  // the lists stay as they are made here
  for (int n = 0; n <= 2; ++n) {
    s->server_count = n;
    walk("servers", n);
  }
  Server* server = &s->servers[1];
  const Server kept = *server;
  s->server = 1;
  s->view = VIEW_CATEGORIES;
  for (int n = 1; n <= CATEGORIES; ++n) {
    server->count = n;
    for (int i = 1; i < n; ++i) snprintf(server->categories[i].id, sizeof server->categories[i].id, "k%d", i);
    walk("categories", n);
  }
  // Down and up a column, also past a last row that has none there, and to the way back.
  server->count = 14;
  put_focus("category:k4");
  const char* const WAY_DOWN[] = {"category:k9", "category:k13", "back"};
  const char* const WAY_UP[] = {"category:k13", "category:k9", "category:k4"};
  for (const char* key : WAY_DOWN) {
    press(OTPV_BTN_DOWN);
    CHECK(focus() == key);
  }
  press(OTPV_BTN_LEFT);  // nothing there
  press(OTPV_BTN_RIGHT);
  for (const char* key : WAY_UP) {
    press(OTPV_BTN_UP);
    CHECK(focus() == key);
  }
  put_focus("category:k11");
  press(OTPV_BTN_DOWN);
  press(OTPV_BTN_UP);
  CHECK(focus() == "category:k11");
  press(OTPV_BTN_RIGHT);  // and a step to the side begins another column
  press(OTPV_BTN_UP);
  CHECK(focus() == "category:k7");
  const int page_keys = s_moves;
  press(OTPV_BTN_L);
  press(OTPV_BTN_R);
  CHECK(focus() == "category:k7" && s_moves == page_keys && !says(tr("翻页")));
  *server = kept;

  s->server = s->category = 0;
  s->view = VIEW_PLAYS;
  Category* c = open_category();
  const Category own = *c;
  Row* rows = (Row*)calloc(26, sizeof *rows);
  for (int i = 0; i < 26; ++i) snprintf(rows[i].of.score_id, sizeof rows[i].of.score_id, "w%d", i);
  c->rows = rows;
  c->ask = nullptr;
  c->started = 1;
  for (int more = 0; more <= 1; ++more)
    for (int n = more; n <= 26; ++n)
      for (c->page = 0; c->page < pages_of(c); ++c->page) {
        c->count = n;
        c->total = n;
        c->next_page = more ? 2 : 0;
        if (c->page < pages_of(c)) walk(more ? "plays with more" : "plays", n * 10 + c->page);
      }
  c->count = 26, c->page = 1, c->next_page = 0;
  put_focus("play:w7");
  press(OTPV_BTN_LEFT);
  press(OTPV_BTN_RIGHT);
  CHECK(focus() == "play:w7");
  for (int i = 0; i < 3; ++i) press(OTPV_BTN_DOWN);
  CHECK(focus() == "next" && c->page == 1);  // and not to another page
  press(OTPV_BTN_LEFT);
  press(OTPV_BTN_LEFT);
  CHECK(focus() == "back");
  press(OTPV_BTN_UP);
  CHECK(focus() == "play:w9");
  put_focus("play:w5");
  press(OTPV_BTN_UP);
  CHECK(focus() == "play:w5" && c->page == 1);
  free(rows);
  *c = own;
  s->view = VIEW_SERVERS;
  s->check_at = 0;
  frame();
}

// ---------------------------------------------------------------- L and R
static void whole_pages() {
  put_plays("fanmade", "game", some("g", 41));
  to_entry();
  open_screen();
  CHECK(settle());
  open_shelf("server:1", "category:game");
  CHECK(settle() && focus() == "play:g0");
  int moves = s_moves, oks = s_oks;
  press(OTPV_BTN_L);  // the first one
  CHECK(open_category()->page == 0 && focus() == "play:g0" && s_moves == moves);
  for (int i = 0; i < 3; ++i) press(OTPV_BTN_DOWN);
  press(OTPV_BTN_R);
  CHECK(open_category()->page == 1 && focus() == "play:g8" && says("2 / 9") && s_moves == moves + 4 && s_oks == oks);
  shot("page_flipped");
  press(OTPV_BTN_L);
  CHECK(open_category()->page == 0 && focus() == "play:g3");
  for (int i = 0; i < 8; ++i) {
    press(OTPV_BTN_R);
    CHECK(settle());
  }
  CHECK(open_category()->page == 8 && focus() == "play:g40" && says("9 / 9"));  // the only one there
  moves = s_moves;
  const int questions = asked_so_far();
  press(OTPV_BTN_R);
  CHECK(open_category()->page == 8 && focus() == "play:g40" && s_moves == moves && s_oks == oks && asked_so_far() == questions && status().empty());
  shot("page_of_one");
  press(OTPV_BTN_DOWN);
  CHECK(focus() == "prev");
  press(OTPV_BTN_L);
  CHECK(open_category()->page == 7 && focus() == "prev");
  press(OTPV_BTN_RIGHT);
  for (int i = 0; i < 6; ++i) press(OTPV_BTN_L);
  CHECK(open_category()->page == 1 && focus() == "next");
  press(OTPV_BTN_LEFT);
  press(OTPV_BTN_CIRCLE);  // the button goes, and the focus to the other
  CHECK(open_category()->page == 0 && focus() == "next" && s_oks == oks + 1);
  press(OTPV_BTN_CIRCLE);
  press(OTPV_BTN_CIRCLE);
  CHECK(open_category()->page == 2 && focus() == "next");
  press(OTPV_BTN_LEFT);
  press(OTPV_BTN_LEFT);
  press(OTPV_BTN_L);
  CHECK(open_category()->page == 1 && focus() == "back");

  // One page has nothing to turn, and says nothing of it.
  put_plays("fanmade", "pop", some("p", 5));
  open_shelf("server:1", "category:pop");
  CHECK(settle() && !says(tr("翻页")) && plates().find("next") == std::string::npos);
  press(OTPV_BTN_R);
  CHECK(open_category()->page == 0 && focus() == "play:p0");

  // The plays after these are on their way: it stops there, says so, and goes on.
  put_plays("fanmade", "rhythm-game", some("r", 45));
  to_entry();
  open_screen();
  CHECK(settle());
  open_shelf("server:1", "category:rhythm-game");
  press(OTPV_BTN_R);
  CHECK(open_category()->page == 0 && focus() == "back" && status() == tr("加载中…"));  // none at all yet
  CHECK(settle() && focus() == "play:r0");
  hang = true;
  for (int i = 0; i < 3; ++i) press(OTPV_BTN_R);
  CHECK(open_category()->page == 3 && focus() == "play:r15" && status() == tr("加载中…") && says("4 / 9"));
  shot("page_coming");
  moves = s_moves;
  press(OTPV_BTN_R);
  CHECK(open_category()->page == 3 && focus() == "play:r15" && s_moves == moves);
  put_focus("next");
  press(OTPV_BTN_CIRCLE);
  CHECK(open_category()->page == 3 && focus() == "next");  // and not the other way by pressing on
  hang = false;
  CHECK(settle() && status().empty() && open_category()->count == 40);
  press(OTPV_BTN_CIRCLE);
  CHECK(open_category()->page == 4 && focus() == "next");

  // They do not come: said, and asked for again by a press, not by a button that is held.
  const std::string second = address("fanmade", "rhythm-game", 2);
  const Answer good = pages[second];
  put(second, {0, "", "NETWORK_TIMEOUT"});
  to_entry();
  open_screen();
  CHECK(settle());
  open_shelf("server:1", "category:rhythm-game");
  CHECK(settle());
  for (int i = 0; i < 3; ++i) {
    press(OTPV_BTN_R);
    CHECK(settle());
  }
  CHECK(open_category()->page == 3 && status() == "NETWORK_TIMEOUT");
  int times = times_asked(second);
  game.held = OTPV_BTN_R;
  frame(OTPV_BTN_R);
  CHECK(settle());
  for (int i = 0; i < 120; ++i) frame();
  CHECK(times_asked(second) == times + 1 && open_category()->page == 3 && focus() == "play:r15" && !open_category()->ask);
  game.held = 0;
  frame();
  put(second, good);
  press(OTPV_BTN_R);
  CHECK(settle() && status().empty() && open_category()->count == 40 && open_category()->page == 3);
  press(OTPV_BTN_R);
  CHECK(open_category()->page == 4 && focus() == "play:r20");
}

// ---------------------------------------------------------------- held down
// When the focus or the page changed, in ms after the press, over so many ms of frames of 1/fps s.
static std::vector<double> held_for(uint32_t button, int fps, double ms) {
  std::vector<double> at;
  game.held = button;
  for (int i = 0; i * 1000.0 / fps < ms; ++i) {
    const std::string before = focus() + std::to_string(open_category() ? open_category()->page : 0);
    game_update(&game, 1.f / (float)fps, 0, 0, i ? 0 : button);
    if (focus() + std::to_string(open_category() ? open_category()->page : 0) != before) at.push_back(i * 1000.0 / fps);
  }
  game.held = 0;
  frame();
  return at;
}
static void timetable(uint32_t button, const char* from, int page, const std::vector<double>& due) {
  for (int fps : {60, 30, 25}) {
    open_category()->page = page;
    put_focus(from);
    const std::vector<double> at = held_for(button, fps, 3000);
    CHECK(at.size() == due.size());
    for (size_t i = 0; i < at.size() && i < due.size(); ++i) CHECK(at[i] > due[i] - 1 && at[i] < due[i] + 1000.0 / fps + 1);  // the first frame after it
  }
}

static void held_down() {
  put_plays("fanmade", "game", some("g", 45));
  to_entry();
  open_screen();
  CHECK(settle());
  open_shelf("server:1", "category:game");
  for (int i = 0; i < 8; ++i) {
    CHECK(settle());
    press(OTPV_BTN_R);
  }
  timetable(OTPV_BTN_DOWN, "play:g0", 0, {0, 200, 320, 440, 560});  // to "next", and stays
  CHECK(focus() == "next");
  timetable(OTPV_BTN_UP, "next", 0, {0, 200, 320, 440, 560});
  CHECK(focus() == "play:g0");
  timetable(OTPV_BTN_R, "play:g2", 0, {0, 350, 700, 1050, 1400, 1750, 2100, 2450});
  CHECK(focus() == "play:g42");
  timetable(OTPV_BTN_L, "play:g42", 8, {0, 350, 700, 1050, 1400, 1750, 2100, 2450});
  timetable(OTPV_BTN_LS_DOWN, "play:g0", 0, {0, 200, 320, 440, 560});  // a stick is no other

  // Another way at once, and no return to the first when that is let go.
  const auto run = [](int frames) { for (int i = 0; i < frames; ++i) frame(); };
  const auto hold = [&](uint32_t button) {
    game.held |= button;
    frame(button);
  };
  const auto let_go = [&] {
    game.held = 0;
    frame();
  };
  open_category()->page = 0;
  put_focus("play:g0");
  hold(OTPV_BTN_DOWN);
  run(13);
  CHECK(focus() == "play:g2");
  hold(OTPV_BTN_UP);
  CHECK(focus() == "play:g1");
  game.held = OTPV_BTN_DOWN;
  run(60);
  CHECK(focus() == "play:g1");
  let_go();

  // A finger on the screen ends it, also where there is nothing.
  hold(OTPV_BTN_DOWN);
  CHECK(focus() == "play:g2");
  game_pointer(&game, OTPV_POINTER_DOWN, 1900, 60);
  run(2);
  game_pointer(&game, OTPV_POINTER_UP, 1900, 60);
  run(60);
  CHECK(focus() == "play:g2");
  let_go();

  // Another view, with the button still down.
  hold(OTPV_BTN_DOWN);
  frame(OTPV_BTN_CROSS);
  CHECK(s->view == VIEW_CATEGORIES && focus() == "category:game");
  run(60);
  CHECK(focus() == "category:game");
  let_go();
  tap_on("category:game");

  // A play is fetched, and that fails: the focus has not gone on meanwhile or after.
  put("fanmade/scores/g0/replay", {404, "{}"});
  put_focus("play:g0");
  hold(OTPV_BTN_DOWN);
  put_focus("play:g0");
  frame(OTPV_BTN_CIRCLE);
  CHECK(s->starting);
  CHECK(settle());
  run(60);
  CHECK(!s->starting && focus() == "play:g0" && status() == tr("该记录已不可用。"));
  let_go();

  // The cover comes over it.
  hold(OTPV_BTN_R);
  const int page = open_category()->page;
  game.cover = 1;
  game.cover_t = 0;
  frame();
  game.cover = 0;
  run(60);
  CHECK(open_category()->page == page);
  let_go();

  // Pages that come while R is held are turned as they come.
  hang = true;
  to_entry();
  hang = false;
  open_screen();
  CHECK(settle());
  open_shelf("server:1", "category:game");
  CHECK(settle());
  hang = true;
  hold(OTPV_BTN_R);
  run(120);
  CHECK(open_category()->page == 3 && status() == tr("加载中…"));
  hang = false;
  CHECK(wait_until([] { return open_category()->page == 8; }));
  CHECK(focus() == "play:g40");
  let_go();
  to_entry();
  open_screen();
  CHECK(settle());
}

// ---------------------------------------------------------------- a battle
static GhostMatch* s_match;
static int s_refuses = 1;
static int take_match(OtpvGame*, GhostMatch* match) {
  if (s_refuses) return 0;
  s_match = match;
  return 1;
}

static void picking() {
  open_shelf("server:1", "category:game");
  CHECK(settle());
  const Play first = some("g", 1)[0];
  struct Case { const char* name; Answer answer; std::string says; };
  char other[128];
  snprintf(other, sizeof other, tr("无法加载该记录（%s）。"), "NETWORK_TIMEOUT");
  std::string old = record_of(first), odd = record_of(first);
  old.replace(old.find("\"isLatest\":true"), 15, "\"isLatest\":false");
  odd.replace(odd.find("\"version\":2"), 11, "\"version\":9");
  const Case CASES[] = {
      {"pick_outdated", {200, old}, tr("该记录之后歌曲已更新，请选择其他记录。")}, {"pick_unreadable", {200, odd}, tr("当前版本无法读取该记录。")},
      {"pick_gone", {404, "{}"}, tr("该记录已不可用。")},                         {"pick_timeout", {0, "", "NETWORK_TIMEOUT"}, other},
      {"pick_no_battle", {200, record_of(first)}, tr("无法开始对战。")},
  };
  ghost_battle_begin = take_match;
  for (const Case& c : CASES) {
    put("fanmade/scores/g0/replay", c.answer);
    hang = true;
    press(OTPV_BTN_CIRCLE);
    char loading[256];
    snprintf(loading, sizeof loading, tr("正在加载 %s 的游玩记录…"), "Player 0");
    CHECK(s->starting && status() == loading && plates().empty());
    if (&c == CASES) shot("picking");
    const int moves = s_moves, oks = s_oks;
    press(OTPV_BTN_CROSS);  // nothing counts meanwhile
    press(OTPV_BTN_RIGHT);
    press(OTPV_BTN_CIRCLE);
    tap(210, 950);
    CHECK(s->starting && s->view == VIEW_PLAYS && s_moves == moves && s_oks == oks);
    hang = false;
    CHECK(settle() && !s->starting && status() == c.says && !s->match && focus() == "play:g0");
    CHECK(says(c.says.c_str()));
    shot(c.name);
    press(OTPV_BTN_DOWN);  // it stays until the player does something
    CHECK(status().empty());
    press(OTPV_BTN_UP);
  }
  fail_with("SERVER_NOT_CONNECTED");
  CHECK(status() == tr("其服务器已离线。"));
  shot("pick_offline");

  press(OTPV_BTN_CIRCLE);
  CHECK(settle() && status() == tr("无法开始对战。") && !s_resume.set);
  s_refuses = 0;
  const int songs = asked_so_far();
  hang = true;
  press(OTPV_BTN_CIRCLE);
  std::swap(game.songs[game.local_songs], game.songs[game.local_songs + 2]);  // as when more lists come
  hang = false;
  CHECK(wait_until([] { return s_match != nullptr; }));
  CHECK(asked_so_far() == songs + 1);  // the song is in the lists
  if (!s_match) return;
  CHECK(s_match->record && s_match->record->input_count == 2 && s_match->course == 3 && s_match->side == 0 && s_match->server == 1 && s_match->score == 1000000);
  CHECK(!strcmp(s_match->nickname, "Player 0") && !strcmp(s_match->score_id, "g0"));
  CHECK(s_match->song_at >= game.local_songs && !strcmp(game.songs[s_match->song_at].online_id, id_of(1).c_str()));
  CHECK(!strcmp(s_match->song.title, "First") && !strcmp(s_match->song.online_id, id_of(1).c_str()) && !s_match->song.search);
  CHECK(s->left);
  const int moves = s_moves;
  press(OTPV_BTN_CROSS);
  press(OTPV_BTN_RIGHT);
  tap(210, 950);
  CHECK(s_moves == moves && s->view == VIEW_PLAYS);
  draw();  // as it is under a closing curtain
  ghost_match_free(s_match);
  s_match = nullptr;
  ghost_select_leave(&game);
  CHECK(!s);
}

// The song of a play that the game's lists do not have, or not that side of.
static void picking_elsewhere() {
  open_screen();
  CHECK(settle());
  Play away = some("away", 1)[0], second = some("two", 1)[0];
  away.song = 77;
  second.song = 3;
  second.side = "p2";
  put_plays("fanmade", "pop", {away, second});
  put("fanmade/scores/away0/replay", {200, record_of(away)});
  put("fanmade/scores/two0/replay", {200, record_of(second)});
  const std::string song = "fanmade/charts/" + id_of(77) + "?by=id", both = "fanmade/charts/" + id_of(3) + "?by=id";
  open_shelf("server:1", "category:pop");
  CHECK(settle());
  press(OTPV_BTN_CIRCLE);
  CHECK(settle() && status() == tr("该记录已不可用。") && times_asked(song) == 1 && !times_asked("fanmade/scores/away0/replay"));
  put(song, {200, chart(77, "Elsewhere", "")});
  press(OTPV_BTN_CIRCLE);
  CHECK(wait_until([] { return s_match != nullptr; }));
  CHECK(s_match && s_match->song_at == -1 && !strcmp(s_match->song.title, "Elsewhere") && s_match->song.server == 1 && s_match->record);
  ghost_match_free(s_match);
  s_match = nullptr;
  s->left = s->starting = 0;  // as if it had not begun
  frame();
  put(both, {200, chart(3, "For two", "\"pop\"", "p1")});  // the second side is not there any more
  tap_on("play:two0");
  CHECK(settle() && status() == tr("该记录之后歌曲已更新，请选择其他记录。"));
  std::string two = chart(3, "For two", "\"pop\"", "p1");
  two.insert(two.rfind("]}"), ",{\"id\":4,\"course\":\"Oni\",\"side\":\"p2\",\"level\":9}");
  put(both, {200, two});
  tap_on("play:two0");
  CHECK(wait_until([] { return s_match != nullptr; }));
  CHECK(s_match && s_match->side == 2 && s_match->song_at >= 0 && !strcmp(s_match->song.title, "For two"));
  ghost_match_free(s_match);
  s_match = nullptr;
  // The game ends with a play on its way.
  s->left = s->starting = 0;  // as if it had not begun
  frame();
  hang = true;
  tap_on("play:two0");
  CHECK(wait_until([] { return hanging.load(); }));
  ghost_select_leave(&game);
  hang = false;
}

// ---------------------------------------------------------------- the result, and the way back
static GhostOutcome outcome(int player, int ghost) {
  GhostOutcome o = {};
  strcpy(o.title, "First");
  strcpy(o.player_name, "Someone");
  strcpy(o.ghost_name, "Rival");
  o.player = {player, 301, 18, 2, 251, 24, 1, 3, 9};
  o.ghost = {ghost, 311, 10, 0, 321, 31, 2, 3, 9};
  return o;
}
static void battle(const char* server, const char* category, int pages, int row, const GhostOutcome& o) {
  open_shelf(server, category);
  CHECK(settle());
  for (int i = 0; i < pages; ++i) {
    press(OTPV_BTN_R);
    CHECK(settle());
  }
  for (int i = 0; i < row; ++i) press(OTPV_BTN_DOWN);
  Play p = some("", 1)[0];
  p.id = focus().substr(5);
  put("fanmade/scores/" + p.id + "/replay", {200, record_of(p)});
  press(OTPV_BTN_CIRCLE);
  CHECK(wait_until([] { return s_match != nullptr; }));
  ghost_match_free(s_match);
  s_match = nullptr;
  ghost_select_leave(&game);
  game.screen = OTPV_SCREEN_RESULT;  // where the battle will have ended
  ghost_select_show(&o);
  open_screen();
}

static void results() {
  open_screen();
  CHECK(settle());
  put_plays("fanmade", "pop", some("p", 2));
  // Won, picked on the third page of a category.
  battle("server:1", "category:game", 2, 3, outcome(987650, 987640));
  CHECK(s->view == VIEW_RESULT && plates() == "ok" && focus() == "ok" && says("WIN") && !says("DRAW") && says("987,650") && says("987,640") && says("Someone") && says("Rival"));
  float player = 0, ghost = 0, won = 0;
  const auto places = [&] {
    draw();
    for (const Said& one : said) {
      if (one.text == "Someone") player = one.y;
      if (one.text == "Rival") ghost = one.y;
      if (one.text == "WIN") won = one.y;
    }
  };
  places();
  CHECK(player == 428 && ghost == 554 && won == 424);  // the winner first
  shot("result_win");
  for (uint32_t nothing : {OTPV_BTN_RIGHT, OTPV_BTN_LEFT, OTPV_BTN_UP, OTPV_BTN_DOWN, OTPV_BTN_L, OTPV_BTN_R}) press(nothing);
  CHECK(focus() == "ok" && s->view == VIEW_RESULT && !says(tr("选择")) && !says(tr("翻页")));
  press(OTPV_BTN_CIRCLE);
  CHECK(s->view == VIEW_PLAYS && settle() && focus() == "play:g13" && open_category()->page == 2 && !strcmp(open_category()->id, "game"));
  CHECK(!s_resume.set);
  press(OTPV_BTN_CROSS);
  CHECK(s->view == VIEW_CATEGORIES);
  press(OTPV_BTN_CROSS);

  // Lost, picked among all of the server's, which are here before the result is closed.
  battle("server:1", "category:", 1, 1, outcome(1, 1000000));
  CHECK(settle());
  places();
  CHECK(player == 554 && ghost == 428 && won == 424);
  shot("result_lose");
  press(OTPV_BTN_CROSS);
  CHECK(s->view == VIEW_PLAYS && focus() == "play:f6" && open_category()->page == 1);

  // Neither, and the play is no longer listed: the page it was on, or the last there is.
  GhostOutcome even = outcome(500000, 500000);
  even.ghost_name[0] = 0;
  even.player.crown = 3;
  even.ghost.crown = 0;
  put_plays("fanmade", "pop", some("p", 12));
  battle("server:1", "category:pop", 2, 1, even);
  put_plays("fanmade", "pop", some("q", 6));
  CHECK(says("DRAW") && !says("WIN") && says(tr("幽灵")));
  int ranks = 0;
  for (const Said& one : said) ranks += one.text == "1";
  CHECK(ranks == 2);
  shot("result_draw");
  tap_on("ok");
  CHECK(settle() && open_category()->page == 1 && focus() == "play:q5" && s->view == VIEW_PLAYS);

  // A battle that was given up opens on the servers, and nothing of it is remembered.
  press(OTPV_BTN_UP);
  s_resume.set = 1;
  ghost_select_leave(&game);
  open_screen();
  CHECK(settle() && s->view == VIEW_SERVERS && !s_resume.set && focus() == "server:1");

  // The category is gone from the server: all of its plays.
  s_resume.set = 1;
  s_resume.server = 1;
  s_resume.page = 1;
  strcpy(s_resume.category, "gone");
  strcpy(s_resume.score_id, "gone");
  const GhostOutcome o = outcome(2, 1);
  ghost_select_leave(&game);
  ghost_select_show(&o);
  open_screen();
  CHECK(settle());
  tap_on("ok");
  CHECK(s->view == VIEW_PLAYS && !open_category()->id[0] && open_category()->page == 1);

  // Its page does not come: that is forgotten with the category.
  s_resume.set = 1;
  strcpy(s_resume.category, "game");
  put(address("fanmade", "game", 1), {0, "", "NETWORK_TIMEOUT"});
  ghost_select_leave(&game);
  ghost_select_show(&o);
  open_screen();
  tap_on("ok");
  CHECK(settle() && s_resume.set && status() == "NETWORK_TIMEOUT");
  open_shelf("server:1", "category:pop");
  CHECK(settle() && open_category()->page == 0 && !s_resume.set);
  put_plays("fanmade", "game", some("g", 45));
}

// ---------------------------------------------------------------- the longest there is
static void longest() {
  std::vector<Play> plays;
  for (int i = 0; i < 5; ++i) {
    Play p = some(i % 2 ? "wide" : "long", 5)[(size_t)i];
    p.nickname = p.title = p.subtitle = "";
    for (int k = 0; k < 40; ++k) {
      p.nickname += i % 2 ? "太" : "W";
      p.title += i % 2 ? "鼓" : "Wonderful ";
      p.subtitle += i % 2 ? "の" : "with a subtitle ";
    }
    p.score = 12345678;
    p.level = 10;
    p.good = 1987, p.ok = 654, p.bad = 321, p.combo = 1987;
    plays.push_back(p);
  }
  put_plays("fanmade", "pop", plays);
  to_entry();
  open_screen();
  CHECK(settle());
  open_shelf("server:1", "category:pop");
  CHECK(settle());
  shot("plays_longest");
  for (long long total : {60LL, 1234LL, 61725LL}) {
    open_category()->total = total;
    open_category()->next_page = 2;
    draw();
    for (const Said& one : said)
      if (one.text.find(" / ") != std::string::npos) {
        printf("%s: size %.1f\n", one.text.c_str(), one.size);
        CHECK(one.left >= 870 && one.right <= 1050);  // between the two buttons
      }
  }
  open_category()->next_page = 0;
  hang = true;
  tap_on("play:wide1");
  shot("picking_longest");
  hang = false;
  wait_until([] { return s_match != nullptr || !s->starting; });
  ghost_match_free(s_match);
  s_match = nullptr;
  ghost_select_leave(&game);
  GhostOutcome o = outcome(12345678, 12345677);
  memset(o.title, 0, sizeof o.title);
  memset(o.player_name, 0, sizeof o.player_name);
  memset(o.ghost_name, 0, sizeof o.ghost_name);
  for (int i = 0; i < 31; ++i) strcat(o.title, "曲");
  for (int i = 0; i < 21; ++i) strcat(o.player_name, "太");
  for (int i = 0; i < 63; ++i) strcat(o.ghost_name, "W");
  o.player = {12345678, 1987, 354, 121, 1987, 1234, 3, 4, 10};
  o.ghost = {12345677, 1987, 354, 121, 1987, 1234, 2, 0, 10};
  ghost_select_show(&o);
  open_screen();
  shot("result_longest");
  draw();
  for (const Said& one : said)
    if (one.text == "121" || one.text == "1234") CHECK(one.right <= 1530 - 34);  // the crown
}

// ---------------------------------------------------------------- the pictures it holds
static void memory() {
  if (!s_draws) return;
  ghost_select_leave(&game);
  open_screen();
  to_entry();
  for (int i = 0; i < 30; ++i) frame(), draw();
  const long before = gfx_soft_bytes();
  long most = 0;
  static const char* const ENTRY[] = {"entry/", "about/", "pad/", "ghost/ghost_board"};
  for (const char* folder : ENTRY) skin_evict(folder);
  const long bare = gfx_soft_bytes();
  open_screen();
  CHECK(settle());
  draw();
  const long servers = gfx_soft_bytes();
  open_shelf("server:1", "category:game");
  CHECK(settle());
  for (int i = 0; i < 4; ++i) tap_on("next"), settle(), draw();
  most = gfx_soft_bytes();
  long pictures = 0;
  static const char* const OWN[] = {"ghost/", "multi/", "game/lane/lane_difficulty.png", "result/score/max_combo_ja.png"};
  for (const char* own : OWN) {
    const long with = gfx_soft_bytes();
    skin_evict(own);
    pictures += with - gfx_soft_bytes();
  }
  printf("textures: %ld KB without a screen, %ld KB on the servers, %ld KB on the plays; the screen's own pictures %ld KB\n", bare / 1024, servers / 1024, most / 1024, pictures / 1024);
  CHECK(pictures > 2000 * 1024 && pictures < 4000 * 1024);
  to_entry();
  for (int i = 0; i < 30; ++i) frame(), draw();
  const long after = gfx_soft_bytes();
  printf("textures: %ld KB on Entry before, %ld KB after\n", before / 1024, after / 1024);
  static const char* const LEFT[] = {"ghost/ghost_bg", "ghost/ghost_mark", "ghost/ghost_face", "ghost/wisp", "ghost/vs", "multi/panel", "multi/plate", "multi/inset", "multi/focus", "multi/disc", "multi/ribbon", "multi/crown", "game/lane/lane_difficulty.png",
                                     "result/score/max_combo_ja.png"};  // the boards are Entry's
  for (const char* own : LEFT) skin_evict(own);
  CHECK(gfx_soft_bytes() == after);  // there were none left
  CHECK(labs(after - before) <= 64 * 1024);  // the letters' sheets may differ
}

// What the screen began with here is what the console is told to read ahead of it.
static void check_lists(const std::string& begun) {
  std::string list = __FILE__;
  const size_t slash = list.rfind('/');
  list = (slash == std::string::npos ? "." : list.substr(0, slash)) + "/../assets/screens.txt";
  fflush(nullptr);
  const auto lines = [](const std::string& path) {
    std::vector<std::string> out;
    char line[300];
    FILE* f = fopen(path.c_str(), "rb");
    while (f && fgets(line, sizeof line, f)) out.push_back(line);
    if (f) fclose(f);
    return out;
  };
  const std::vector<std::string> known = lines(list);
  int seen = 0;
  for (const std::string& line : lines(begun)) {
    if (line.compare(0, 6, "ghost ")) continue;
    ++seen;
    bool there = false;
    for (const std::string& one : known) there |= one == line;
    if (!there) ++failures, printf("not in screens.txt: %s", line.c_str());
  }
  CHECK(seen >= 11);
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  setvbuf(stdout, nullptr, _IOLBF, 0);
  setenv("TZ", "Asia/Tokyo", 1);
  tzset();
  s_lang = getenv("OTPV_LANG") ? getenv("OTPV_LANG") : "zh";
  lang_set_system(s_lang == "en" ? LANG_EN : s_lang == "ja" ? LANG_JA : LANG_ZH);
  s_dir = argv[1];
  s_draws = argc > 4;
  const std::string begun = s_dir + "/begun.txt";
  if (s_draws) {
    setenv("OTPV_SCREEN_LISTS", begun.c_str(), 1);
    static const char* const FACES[3] = {"ui.ttf", "title.ttf", "zh.ttf"};
    skin_set_root(argv[2]);
    don3d_set_root(argv[2]);
    stage_set_root(argv[4]);
    for (int i = 0; i < 3; ++i) gfx_font_load(i, (std::string(argv[3]) + "/" + FACES[i]).c_str());
    ui_font_load_table((std::string(argv[3]) + "/faces.bin").c_str());
  }
  mkdir((s_dir + "/songs").c_str(), 0755);
  char day[11];
  local_day(1782918000, day);  // midnight in Tokyo, the day before in London
  CHECK(!strcmp(day, "2026-07-02"));
  local_day(1782917999, day);
  CHECK(!strcmp(day, "2026-07-01"));
  local_day(0, day);
  CHECK(!day[0]);
  char number[32];
  CHECK((with_commas(0, number), !strcmp(number, "0")) && (with_commas(999, number), !strcmp(number, "999")) && (with_commas(1000, number), !strcmp(number, "1,000")) &&
        (with_commas(12345678, number), !strcmp(number, "12,345,678")));

  put_plays("fanmade", "", some("f", 45));
  put_plays("official", "", some("o", 3));
  const OtpvCallbacks cb = {act, nullptr};
  game_init(&game, (s_dir + "/songs").c_str(), nullptr, nullptr, cb);
  entry_has_none();
  without_servers(s_dir.c_str());
  servers_and_categories();
  paging();
  given_up();
  messages();
  put_plays("fanmade", "game", some("g", 45));
  fingers();
  directions();
  whole_pages();
  held_down();
  picking();
  picking_elsewhere();
  results();
  longest();
  memory();
  if (s_draws) check_lists(begun);
  // The game ends in the middle of it.
  open_screen();
  game_fini(&game);
  CHECK(!s);
  online_stop();
  printf("%d checks, %d failures\n%s\n", checks, failures, failures ? "FAILED" : "PASSED");
  return failures != 0;
}
