// The servers' recorded plays (online_replays.cpp), against a site that lives in this file: every answer it may give,
// questions given up, and the end of the game while one is out.
//   online_replays_test <empty folder>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "../src/net.h"
#include "../src/online_replays.h"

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
  size_t cut = 0;                      // so many bytes of it, and then no more: a connection that broke
};
static std::mutex site_mutex;
static std::map<std::string, Answer> pages;
static std::vector<std::string> asked;
static std::atomic<bool> hang{false}, hanging{false}, lists_down{false};
static std::atomic<int> clients{0}, made{0}, strange{0};  // of the thread that asks for replays
static const std::string SOURCE = "https://net.ourtaiko.org/api/v2/sources/fanmade";

bool net_start(const std::string&) { return true; }
void net_stop() {}
void net_log(const char*) {}
NetClient::NetClient() : handle_(nullptr) {}
NetClient::~NetClient() {
  if (handle_) --clients;
}

static bool about_replays(const std::string& url) {
  return url.find("/replays?") != std::string::npos || url.find("/replay", url.size() - 7) != std::string::npos || url.find("?by=id") != std::string::npos;
}

NetReply NetClient::send(const NetRequest& r, const std::atomic<bool>& cancel) {
  NetReply out;
  if (cancel) return out;
  if (!about_replays(r.url)) {  // the lists, which this test needs once
    if (lists_down || r.url.find("parts=catalog") == std::string::npos) return out.status = 404, out;
    const std::string lists = "{\"sources\":[{\"id\":\"fanmade\",\"name\":\"Fanmade\",\"catalog\":{\"categories\":[],\"charts\":[{\"id\":\"1\",\"title\":\"T\",\"difficulties\":[{\"id\":1,\"course\":\"Oni\",\"side\":\"single\",\"level\":1}]}],\"playlists\":[],\"genreFrame\":10,\"danVersion\":1}}]}";
    out.status = 200;
    if (r.sink) r.sink(lists.data(), lists.size());
    else out.body = lists;
    return out;
  }
  if (!handle_) handle_ = &clients, ++clients, ++made;
  if (r.timeout_sec != 10 || r.method != "GET" || !r.bearer.empty() || !r.body.empty() || !r.sink) ++strange;
  while (hang && !cancel) hanging = true, usleep(500);
  hanging = false;
  Answer a;
  {
    std::lock_guard<std::mutex> lock(site_mutex);
    asked.push_back(r.url);
    const auto page = pages.find(r.url);
    a = page == pages.end() ? Answer{404, "{\"error\":\"nothing\"}"} : page->second;
  }
  if (cancel) return out;
  const size_t whole = a.cut ? a.cut : a.body.size();
  if (a.status == 200)
    for (size_t at = 0; at < whole; at += 1000)
      if (!r.sink(a.body.data() + at, std::min<size_t>(1000, whole - at))) return out.code = "NETWORK_ERROR", out;
  if (a.status == 0 || a.cut) return out.code = a.code, out.timed_out = !strcmp(a.code, "NETWORK_TIMEOUT"), out;
  out.status = a.status;
  if (a.status != 200) out.body = a.body;
  return out;
}

static void put(const std::string& path, const Answer& a) {
  std::lock_guard<std::mutex> lock(site_mutex);
  pages[SOURCE + path] = a;
}
static size_t times_asked() {
  std::lock_guard<std::mutex> lock(site_mutex);
  return asked.size();
}
static std::string last_asked() {
  std::lock_guard<std::mutex> lock(site_mutex);
  return asked.empty() ? "" : asked.back();
}

template <class F>
static bool wait_until(F done, int ms = 10000) {
  for (int i = 0; i < ms; ++i) {
    if (done()) return true;
    usleep(1000);
  }
  return false;
}
static bool answered(const OnlineReplayAsk* ask) {
  return wait_until([&] { return online_replay_answered(ask) != 0; });
}

// ---------------------------------------------------------------- what it says
static const std::string SONG(32, '7');

static std::string with(std::string text, const std::string& from, const std::string& to) {
  const size_t at = text.find(from);
  if (at == std::string::npos) {
    printf("the test's own mistake: no %s\n", from.c_str());
    ++failures;
    return text;
  }
  return text.replace(at, from.size(), to);
}

static const std::string ROW = "{\"id\":\"made-up_1\",\"userId\":\"nobody\",\"songId\":\"" + SONG +
    "\",\"course\":\"Oni\",\"side\":\"single\",\"title\":\"A title\",\"subtitle\":\"\",\"nickname\":\"Player\",\"difficultyId\":12345678901,\"score\":987650,"
    "\"level\":9,\"good\":300,\"ok\":20,\"bad\":1,\"max_combo\":250,\"ClearStatus\":1,\"isLatest\":true,\"submittedAt\":\"2026-12-25T10:20:30.123Z\",\"more\":[{}]}";
static std::string page_of(const std::string& rows, const char* rest = ",\"total\":45,\"pageSize\":20,\"page\":1}") { return "{\"items\":[" + rows + "]" + rest; }

static const std::string RECORD = "{\"version\":2,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":[[100.5,1],[90,3]],\"options\":{\"speed\":10,\"inverse\":false,"
    "\"display\":false,\"random\":1,\"flipped\":[2]},\"client\":{\"platform\":\"x\"}}";
static const std::string PLAY = "{\"score\":" + ROW + ",\"replay\":" + RECORD + "}";
static const std::string CHART = "{\"id\":\"" + SONG + "\",\"numberId\":4321,\"title\":\"Elsewhere\",\"subtitle\":\"--Sub\",\"maker\":\"M\",\"titleTranslations\":{},\"subtitleTranslations\":{},"
    "\"bpm\":240,\"offset\":-1.5,\"demoStart\":3,\"audioHash\":\"" + std::string(64, 'c') + "\",\"categoryIds\":[],\"difficulties\":["
    "{\"id\":3,\"course\":\"Easy\",\"side\":\"single\",\"level\":2,\"maker\":\"\",\"branching\":false},{\"id\":5,\"course\":\"Oni\",\"side\":\"single\",\"level\":9,\"maker\":\"\",\"branching\":false}]}";

static OnlineReplay listed() {
  OnlineReplay r = {};
  r.server = 1;
  strcpy(r.score_id, "made-up_1");
  strcpy(r.song_id, SONG.c_str());
  r.course = 3;
  return r;
}

static std::string page_error(const Answer& a) {
  put("/replays?page=1&sort=recent", a);
  OnlineReplayAsk* ask = online_replay_ask_page(1, nullptr, 1, 0);
  CHECK(answered(ask));
  const std::string error = online_replay_error(ask);
  CHECK((online_replay_page(ask) != nullptr) == error.empty());
  CHECK(!online_replay_take_record(ask) && !online_replay_song(ask));
  online_replay_forget(ask);
  return error;
}
static std::string record_error(const Answer& a) {
  put("/scores/made-up_1/replay", a);
  const OnlineReplay of = listed();
  OnlineReplayAsk* ask = online_replay_ask_record(&of);
  CHECK(answered(ask));
  const std::string error = online_replay_error(ask);
  Replay* const record = online_replay_take_record(ask);
  CHECK((record != nullptr) == error.empty());
  CHECK(!online_replay_take_record(ask) && !online_replay_page(ask) && !online_replay_song(ask));
  if (record) CHECK(record->input_count == 2 && record->inputs[1].ms == 90 && record->inputs[1].type == 3 && record->flipped_count == 1 && record->random == 1);
  replay_free(record);
  online_replay_forget(ask);
  return error;
}
static std::string song_error(const Answer& a) {
  put("/charts/" + SONG + "?by=id", a);
  const OnlineReplay of = listed();
  OnlineReplayAsk* ask = online_replay_ask_song(&of);
  CHECK(answered(ask));
  const std::string error = online_replay_error(ask);
  CHECK((online_replay_song(ask) != nullptr) == error.empty());
  online_replay_forget(ask);
  return error;
}

static void lists() {
  put("/replays?page=2&sort=score&categoryId=a%20%26%2F%E6%BC%A2", {200, page_of(ROW + "," + with(ROW, "\"made-up_1\"", "\"another\""))});
  OnlineReplayAsk* ask = online_replay_ask_page(1, "a &/漢", 2, 1);
  CHECK(answered(ask));
  CHECK(!strcmp(online_replay_error(ask), ""));
  const OnlineReplayPage* page = online_replay_page(ask);
  CHECK(page && page->server == 1 && page->page == 2 && page->total == 45 && page->page_size == 20 && page->more && page->count == 2 && !page->skipped);
  if (page && page->count == 2) {
    const OnlineReplay& r = page->items[0];
    CHECK(r.server == 1 && !strcmp(r.score_id, "made-up_1") && !strcmp(r.user_id, "nobody") && SONG == r.song_id && r.course == 3 && r.side == 0);
    CHECK(!strcmp(r.title, "A title") && !*r.subtitle && !strcmp(r.nickname, "Player") && r.difficulty_id == 12345678901LL && r.score == 987650);
    CHECK(r.level == 9 && r.good == 300 && r.ok == 20 && r.bad == 1 && r.max_combo == 250 && r.clear_status == 1 && r.latest);
    CHECK(r.submitted_at == 1798194030);
    CHECK(!strcmp(page->items[1].score_id, "another"));
  }
  online_replay_forget(ask);

  // Rows this version cannot play are passed over, and the last page has none after it.
  std::string rows = ROW;
  for (const auto& change : std::vector<std::pair<std::string, std::string>>{
           {"\"made-up_1\"", "\"a/b\""}, {"\"made-up_1\"", "\"\""}, {"\"made-up_1\"", "\"" + std::string(65, 'a') + "\""}, {SONG, "../x"}, {SONG, "0123"}, {SONG, std::string(19, '1')},
           {SONG, std::string(32, 'A')}, {"\"Oni\"", "\"Tower\""}, {"\"single\"", "\"double\""}})
    rows += "," + with(ROW, change.first, change.second);
  rows += "," + with(with(ROW, SONG, "4321"), "\"single\"", "\"p2\"") + "," + with(with(ROW, "true", "1"), "2026-12-25T10:20:30.123Z", "yesterday");
  std::string longer;
  for (int i = 0; i < 200; ++i) longer += "漢";
  rows += "," + with(with(ROW, "A title", longer), "10:20:30.123Z", "10:20:30+09:00");
  put("/replays?page=3&sort=recent", {200, page_of(rows)});
  ask = online_replay_ask_page(1, "", 3, 0);
  CHECK(answered(ask));
  page = online_replay_page(ask);
  CHECK(page && page->count == 4 && page->skipped == 9 && !page->more);
  if (page && page->count == 4) {
    CHECK(!strcmp(page->items[1].song_id, "4321") && page->items[1].side == 2);
    CHECK(!page->items[2].latest && page->items[2].submitted_at == 0);
    CHECK(strlen(page->items[3].title) == 93 && !strncmp(page->items[3].title, longer.c_str(), 93));
    CHECK(page->items[3].submitted_at == 1798194030 - 9 * 3600);
  }
  online_replay_forget(ask);

  CHECK(page_error({200, page_of("")}).empty());
  CHECK(page_error({200, page_of("", ",\"total\":0,\"pageSize\":0}")}).empty());
  CHECK(page_error({200, "{\"pageSize\":20,\"total\":1,\"items\":[" + ROW + "]}"}).empty());
  for (const char* text : {"", "[]", "null", "nonsense", "{\"items\":[", "{\"items\":[]", "{\"total\":1,}", "\x01\x02"}) CHECK(page_error({200, text}) == "API_JSON_INVALID");
  CHECK(page_error({200, page_of(ROW).substr(0, 300)}) == "API_JSON_INVALID");
  CHECK(page_error({200, "{}"}) == "API_REPLAY_INVALID");
  CHECK(page_error({200, "{\"items\":{},\"total\":1,\"pageSize\":1}"}) == "API_REPLAY_INVALID");
  CHECK(page_error({200, page_of("", "}")}) == "API_NUMBER_INVALID");
  CHECK(page_error({200, page_of("", ",\"total\":-1,\"pageSize\":20}")}) == "API_NUMBER_INVALID");
  CHECK(page_error({200, page_of("", ",\"total\":1.5,\"pageSize\":20}")}) == "API_NUMBER_INVALID");
  CHECK(page_error({200, page_of(ROW + ",7")}) == "API_STRING_INVALID");
  // One wrong field and the whole page is refused, as upstream does.
  for (const char* field : {"id", "userId", "songId", "course", "side", "title", "subtitle", "nickname", "submittedAt"})
    CHECK(page_error({200, page_of(ROW + "," + with(ROW, std::string("\"") + field + "\":", std::string("\"") + field + "\":3,\"x\":"))}) == "API_STRING_INVALID");
  for (const char* field : {"difficultyId", "score", "level", "good", "ok", "bad", "max_combo", "ClearStatus"})
    CHECK(page_error({200, page_of(ROW + "," + with(ROW, std::string("\"") + field + "\":", std::string("\"") + field + "\":\"3\",\"x\":"))}) == "API_NUMBER_INVALID");
}

static void network_errors(std::string (*error)(const Answer&), const std::string& good, const char* missing) {
  CHECK(error({404, "{}"}) == missing);
  for (int status : {204, 301, 400, 401, 403, 429, 500, 503}) CHECK(error({status, "<html>"}) == "HTTP_" + std::to_string(status));
  for (const char* code : {"NETWORK_DNS_ERROR", "NETWORK_CONNECT_ERROR", "NETWORK_PROXY_DNS_ERROR", "NETWORK_TIMEOUT", "TLS_CERTIFICATE_VERIFY_FAILED", "TLS_HANDSHAKE_FAILED", "NETWORK_ERROR"})
    CHECK(error({0, "", code}) == code);
  // What came before the connection broke is not taken for an answer, though it be whole.
  CHECK(error({200, good, "NETWORK_ERROR", good.size()}) == "NETWORK_ERROR");
  CHECK(error({200, good, "NETWORK_TIMEOUT", good.size() / 2}) == "NETWORK_TIMEOUT");
  CHECK(error({200, std::string(6 << 20, ' ') + good}) == "RESPONSE_SIZE_LIMIT_EXCEEDED");
  CHECK(error({200, good}).empty());  // and the next one is as good as ever
}

static void records() {
  CHECK(record_error({200, PLAY}).empty());
  CHECK(last_asked() == SOURCE + "/scores/made-up_1/replay");
  CHECK(record_error({200, "{\"replay\":" + RECORD + ",\"score\":" + ROW + "}"}).empty());
  for (const char* text : {"", "[]", "{", "{\"score\":"}) CHECK(record_error({200, text}) == "API_JSON_INVALID");
  for (size_t cut : {PLAY.size() - 1, PLAY.size() - 60, PLAY.size() / 2}) CHECK(record_error({200, PLAY.substr(0, cut)}) == "API_JSON_INVALID");
  CHECK(record_error({200, "{}"}) == "API_STRING_INVALID");
  CHECK(record_error({200, "{\"score\":3}"}) == "API_STRING_INVALID");
  CHECK(record_error({200, with(PLAY, "\"made-up_1\"", "\"made-up_2\"")}) == "API_REPLAY_INVALID");
  CHECK(record_error({200, with(PLAY, SONG, std::string(32, '8'))}) == "API_REPLAY_INVALID");
  CHECK(record_error({200, with(PLAY, "\"Oni\"", "\"Edit\"")}) == "API_REPLAY_INVALID");
  CHECK(record_error({200, with(PLAY, "\"single\"", "\"p1\"")}) == "API_REPLAY_INVALID");
  CHECK(record_error({200, with(PLAY, "\"single\"", "1")}) == "API_STRING_INVALID");
  CHECK(record_error({200, with(PLAY, "\"isLatest\":true", "\"isLatest\":false")}) == "REPLAY_OUTDATED");
  CHECK(record_error({200, with(PLAY, "\"isLatest\":true", "\"isLatest\":\"true\"")}) == "REPLAY_OUTDATED");
  CHECK(record_error({200, with(with(PLAY, "\"isLatest\":true", "\"isLatest\":false"), "\"version\":2", "\"version\":9")}) == "REPLAY_OUTDATED");  // before the record is looked at
  CHECK(record_error({200, with(PLAY, "\"version\":2", "\"version\":9")}) == "REPLAY_UNREADABLE");
  CHECK(record_error({200, with(PLAY, "[90,3]", "[90,4]")}) == "REPLAY_UNREADABLE");
  CHECK(record_error({200, with(PLAY, RECORD, "null")}) == "REPLAY_UNREADABLE");
  CHECK(record_error({200, "{\"score\":" + ROW + "}"}) == "REPLAY_UNREADABLE");
}

static void songs() {
  put("/charts/" + SONG + "?by=id", {200, CHART});
  const OnlineReplay of = listed();
  OnlineReplayAsk* ask = online_replay_ask_song(&of);
  CHECK(answered(ask));
  const OtpvSongEntry* song = online_replay_song(ask);
  CHECK(song && !strcmp(song->title, "Elsewhere") && song->server == 1 && SONG == song->online_id && !song->search);
  online_replay_forget(ask);
  CHECK(song_error({200, "{"}) == "API_JSON_INVALID");
  CHECK(song_error({200, "[]"}) == "API_JSON_INVALID");
  CHECK(song_error({200, with(CHART, SONG, std::string(32, '8'))}) == "API_ID_INVALID");
  CHECK(song_error({200, with(CHART, "\"difficulties\":", "\"difficulties\":3,\"x\":")}) == "API_DIFFICULTIES_INVALID");
  CHECK(song_error({200, with(CHART, "\"Oni\"", "\"Hard\"")}) == "REPLAY_OUTDATED");
  CHECK(song_error({200, with(with(CHART, "\"Oni\"", "\"Dan\""), "\"Easy\"", "\"Tower\"")}) == "CHART_NOT_FOUND");
}

// ---------------------------------------------------------------- asked, and not waited for
static void given_up() {
  put("/replays?page=1&sort=recent", {200, page_of(ROW)});
  put("/scores/made-up_1/replay", {200, PLAY});
  const OnlineReplay of = listed();
  const auto from = std::chrono::steady_clock::now();
  hang = true;
  OnlineReplayAsk* first = online_replay_ask_page(1, nullptr, 1, 0);
  CHECK(wait_until([] { return hanging.load(); }));
  OnlineReplayAsk* second = online_replay_ask_record(&of);
  OnlineReplayAsk* third = online_replay_ask_page(1, nullptr, 1, 0);
  const size_t before = times_asked();
  CHECK(!online_replay_answered(first) && !*online_replay_error(first) && !online_replay_page(first) && !online_replay_take_record(second));
  online_replay_forget(second);  // still in line: never asked
  online_replay_forget(first);
  CHECK(std::chrono::steady_clock::now() - from < std::chrono::seconds(5));
  hang = false;
  CHECK(answered(third) && online_replay_page(third));
  CHECK(times_asked() - before <= 2);
  online_replay_forget(third);
  online_replay_forget(nullptr);

  // One left alone in any state of its answer.
  for (int i = 0; i < 400; ++i) {
    OnlineReplayAsk* ask = i % 2 ? online_replay_ask_record(&of) : online_replay_ask_page(1, nullptr, 1, 0);
    if (i % 5 == 0) CHECK(answered(ask));
    else if (i % 3) usleep((useconds_t)(i % 7 * 100));
    online_replay_forget(ask);
  }
  // In the order they were asked.
  std::vector<OnlineReplayAsk*> asks;
  hang = true;
  for (int i = 1; i <= 20; ++i) asks.push_back(online_replay_ask_page(1, nullptr, 100 + i, 0));
  const size_t from_here = times_asked();
  hang = false;
  for (OnlineReplayAsk* ask : asks) {
    CHECK(answered(ask) && !strcmp(online_replay_error(ask), "HTTP_404"));
    online_replay_forget(ask);
  }
  std::lock_guard<std::mutex> lock(site_mutex);
  bool in_order = asked.size() - from_here == 20;
  for (int i = 0; in_order && i < 20; ++i) in_order = asked[from_here + (size_t)i] == SOURCE + "/replays?page=" + std::to_string(101 + i) + "&sort=recent";
  CHECK(in_order);
}

static bool connect(const char* dir) { return online_start(dir, nullptr, "", "secret") && wait_until([] { return online_connected() != 0; }); }

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  const OnlineReplay of = listed();
  // Before anything is there, and while no list came.
  OnlineReplayAsk* ask = online_replay_ask_page(1, nullptr, 1, 0);
  CHECK(online_replay_answered(ask) && !strcmp(online_replay_error(ask), "SERVER_NOT_CONNECTED"));
  online_replay_forget(ask);
  lists_down = true;
  CHECK(online_start(argv[1], nullptr, "", "secret"));
  ask = online_replay_ask_record(&of);
  CHECK(online_replay_answered(ask) && !strcmp(online_replay_error(ask), "SERVER_NOT_CONNECTED"));
  online_replay_forget(ask);
  online_stop();
  lists_down = false;

  CHECK(connect(argv[1]));
  if (!online_connected()) return printf("FAILED\n"), 1;
  usleep(300000);
  CHECK(times_asked() == 0 && made == 0);  // nobody asked: no request, no connection
  for (int server : {0, 3, -1}) {
    ask = online_replay_ask_page(server, nullptr, 1, 0);
    CHECK(online_replay_answered(ask) && !strcmp(online_replay_error(ask), "SERVER_NOT_CONNECTED"));
    online_replay_forget(ask);
  }
  CHECK(made == 0);
  lists();
  records();
  songs();
  network_errors(page_error, page_of(ROW), "HTTP_404");
  network_errors(record_error, PLAY, "REPLAY_NOT_FOUND");
  network_errors(song_error, CHART, "CHART_NOT_FOUND");
  given_up();
  CHECK(made == 1);  // one connection for all of it
  CHECK(strange == 0);

  // The thread leaves when nobody asks any more, and another comes for the next one.
  if (!getenv("OTPV_QUICK")) {
    CHECK(clients == 1);
    CHECK(wait_until([] { return clients == 0; }, 60000));
    usleep(100000);
    CHECK(page_error({200, page_of(ROW)}).empty() && clients == 1 && made == 2);
  }

  // The game ends with one question out, one in line and one answered; each is still its holder's.
  put("/scores/made-up_1/replay", {200, PLAY});
  OnlineReplayAsk* done = online_replay_ask_record(&of);
  CHECK(answered(done));
  hang = true;
  OnlineReplayAsk *out = online_replay_ask_page(1, nullptr, 1, 0), *next = online_replay_ask_record(&of), *left = online_replay_ask_record(&of);
  online_replay_forget(left);
  CHECK(wait_until([] { return hanging.load(); }));
  const auto from = std::chrono::steady_clock::now();
  online_stop();
  CHECK(std::chrono::steady_clock::now() - from < std::chrono::seconds(5));
  CHECK(clients == 0);
  CHECK(!strcmp(online_replay_error(out), "DOWNLOAD_CANCELLED") && !strcmp(online_replay_error(next), "DOWNLOAD_CANCELLED"));
  Replay* const record = online_replay_take_record(done);
  CHECK(record != nullptr);
  replay_free(record);
  for (OnlineReplayAsk* one : {out, next, done}) online_replay_forget(one);
  hang = false;

  // And begins again.
  CHECK(connect(argv[1]));
  CHECK(record_error({200, PLAY}).empty());
  for (int i = 0; i < 20; ++i) {  // ended at any point of a question
    ask = online_replay_ask_record(&of);
    usleep((useconds_t)(i * 50));
    online_stop();
    CHECK(online_replay_answered(ask));
    online_replay_forget(ask);
    CHECK(connect(argv[1]));
  }
  online_stop();
  printf("%d checks, %d failures\n%s\n", checks, failures, failures ? "FAILED" : "PASSED");
  return failures != 0;
}
