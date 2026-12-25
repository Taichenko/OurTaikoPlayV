#include "online_replays.h"

#include <pthread.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#include "json.h"
#include "net.h"
#include "threads_vita.h"

namespace {

constexpr int TIMEOUT_SEC = 10;
constexpr int LINGER_MS = 30000, LOOK_MS = 20;  // a handshake takes the console longer than any of these answers
// A page is some 14 KB. The longest record there may be, written without spaces, stays under 4 MB.
constexpr size_t PAGE_LIMIT = 256 << 10, SONG_LIMIT = 1 << 20, RECORD_LIMIT = 4 << 20;
const char* const CANCELLED = "DOWNLOAD_CANCELLED";

}  // namespace

// The game's thread and the one that asks share these with nothing but atomics: a lock would keep one of the kernel's
// semaphores also while nobody looks at any replay.
struct OnlineReplayAsk {
  enum Kind { PAGE, RECORD, SONG } kind = PAGE;
  std::atomic<int> holders{1};
  std::atomic<bool> cancel{false}, answered{false};
  OnlineReplayAsk* next = nullptr;  // of `waiting`

  std::string category;
  int by_score = 0;
  OnlineReplay listed = {};

  std::string error;
  OnlineReplayPage page = {};  // its server and number are part of the question
  std::vector<OnlineReplay> items;
  Replay* record = nullptr;
  OtpvSongEntry song = {};

  ~OnlineReplayAsk() { replay_free(record); }
};

namespace {

typedef OnlineReplayAsk Ask;

std::atomic<Ask*> waiting{nullptr};  // asked and not seen by the thread, the last one first
std::atomic<bool> resting{true};     // the thread takes no more of them; whoever clears it sees to those that wait
std::atomic<bool> leaving{false};
pthread_t thread;
bool begun;              // `thread` is to be joined
std::vector<Ask*> mine;  // those the game holds

void release(Ask* ask) {
  if (ask->holders.fetch_sub(1, std::memory_order_acq_rel) == 1) delete ask;
}

void answer(Ask* ask, const std::string& error) {
  ask->error = error;
  ask->answered.store(true, std::memory_order_release);
}

template <size_t N>
void put(char (&out)[N], const std::string& text) {
  size_t n = std::min(text.size(), N - 1);
  while (n < text.size() && n > 0 && ((unsigned char)text[n] & 0xC0) == 0x80) --n;  // no half character
  memcpy(out, text.data(), n);
  out[n] = 0;
}

// Uri.EscapeDataString
std::string escaped(const std::string& text) {
  std::string out;
  for (unsigned char c : text) {
    char hex[4];
    snprintf(hex, sizeof hex, "%%%02X", c);
    if (c < 128 && (isalnum(c) || strchr("-_.~", c))) out += (char)c;
    else out += hex;
  }
  return out;
}

bool safe_id(const std::string& s) {
  return !s.empty() && s.size() <= 64 &&
         std::all_of(s.begin(), s.end(), [](unsigned char c) { return c < 128 && (isalnum(c) || c == '-' || c == '_'); });
}

// Json.ChartId
bool chart_id(const std::string& s) {
  if (s.size() == 32 && s.find_first_not_of("0123456789abcdef") == std::string::npos) return true;
  return !s.empty() && s.size() <= 18 && s[0] != '0' && s.find_first_not_of("0123456789") == std::string::npos;
}

int side_of(const std::string& side) { return side == "single" ? 0 : side == "p1" ? 1 : side == "p2" ? 2 : -1; }

// "2026-12-25T01:02:03.4Z", or with "+09:00" for the Z.
long long seconds_of(const std::string& text) {
  int year, month, day, hour, minute, second, used = 0;
  if (sscanf(text.c_str(), "%4d-%2d-%2d%*1[T ]%2d:%2d:%2d%n", &year, &month, &day, &hour, &minute, &second, &used) != 6 || !used) return 0;
  if (year < 1970 || month < 1 || month > 12 || day < 1 || day > 31 || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 60) return 0;
  const char* rest = text.c_str() + used;
  if (*rest == '.') rest += 1 + strspn(rest + 1, "0123456789");
  int off_hour = 0, off_minute = 0;
  const char sign = *rest;
  if ((sign == '+' || sign == '-') && sscanf(rest + 1, "%2d:%2d", &off_hour, &off_minute) != 2) return 0;
  // days since 1970, the year beginning in March
  const int y = month > 2 ? year : year - 1, m = month > 2 ? month - 3 : month + 9;
  const long long days = 365LL * y + y / 4 - y / 100 + y / 400 + (153 * m + 2) / 5 + day - 1 - 719468;
  return ((days * 24 + hour) * 60 + minute - (sign == '-' ? -1 : 1) * (off_hour * 60 + off_minute)) * 60 + second;
}

// ---------------------------------------------------------------- the answers' fields

// Reads the wanted fields of an object, whose order they have in `out`; the others are passed over.
bool read_fields(JsonReader& in, const char* const* names, int count, Json* out) {
  for (int i = 0; i < count; ++i) out[i] = Json();
  if (in.type() != Json::OBJECT) return in.value(nullptr);
  return in.object([&](const std::string& key) {
    for (int i = 0; i < count; ++i)
      if (key == names[i]) return in.scalar(&out[i]);
    return in.value(nullptr);
  });
}

// Json.Str and Json.Number: the first field that is none names the error of the whole answer.
struct Fields {
  std::string error;
  std::string str(const Json& v) {
    if (v.type != Json::STRING) fail("API_STRING_INVALID");
    return v.text;
  }
  long long number(const Json& v) {
    if (v.type == Json::NUMBER && v.whole && v.number >= 0 && v.number < 9e18) return (long long)v.number;
    fail("API_NUMBER_INVALID");
    return 0;
  }
  int small(const Json& v) { return (int)std::min<long long>(number(v), INT_MAX); }
  void fail(const char* code) {
    if (error.empty()) error = code;
  }
};

enum { ID, USER, SONG, COURSE, SIDE, TITLE, SUBTITLE, NICKNAME, DIFFICULTY, SCORE, LEVEL, GOOD, OK, BAD, COMBO, CLEAR, LATEST, SUBMITTED, ROW_FIELDS };
const char* const ROW[ROW_FIELDS] = {"id",    "userId", "songId", "course", "side", "title", "subtitle",  "nickname",    "difficultyId",
                                     "score", "level",  "good",   "ok",     "bad",  "max_combo", "ClearStatus", "isLatest", "submittedAt"};

bool yes(const Json& v) { return v.type == Json::BOOL && v.number != 0; }

// OnlineReplay.From. False for a row this version cannot play, which the list skips.
bool row_of(const Json* v, int server, Fields& fields, OnlineReplay* out) {
  OnlineReplay r = {};
  r.server = server;
  const std::string id = fields.str(v[ID]), user = fields.str(v[USER]), song = fields.str(v[SONG]), course = fields.str(v[COURSE]), side = fields.str(v[SIDE]);
  put(r.title, fields.str(v[TITLE]));
  put(r.subtitle, fields.str(v[SUBTITLE]));
  put(r.nickname, fields.str(v[NICKNAME]));
  r.difficulty_id = fields.number(v[DIFFICULTY]);
  r.score = fields.number(v[SCORE]);
  r.level = fields.small(v[LEVEL]);
  r.good = fields.small(v[GOOD]);
  r.ok = fields.small(v[OK]);
  r.bad = fields.small(v[BAD]);
  r.max_combo = fields.small(v[COMBO]);
  r.clear_status = fields.small(v[CLEAR]);
  r.latest = yes(v[LATEST]);
  r.submitted_at = seconds_of(fields.str(v[SUBMITTED]));
  r.course = online_course(course);
  r.side = side_of(side);
  put(r.score_id, id);
  put(r.user_id, user);
  put(r.song_id, song);
  *out = r;
  return safe_id(id) && chart_id(song) && r.course >= 0 && r.side >= 0;
}

// ---------------------------------------------------------------- the questions, on the thread

// OnlineEndpoint.SendAsync. Returns "" or the error's code.
std::string get(NetClient& net, const Ask& ask, const std::string& url, size_t limit, std::string* body) {
  bool over = false;
  NetRequest request;
  request.url = url;
  request.timeout_sec = TIMEOUT_SEC;
  request.sink = [&](const char* data, size_t size) {
    over = size > limit - body->size();
    if (!over) body->append(data, size);
    return !over;
  };
  const NetReply reply = net.send(request, ask.cancel);
  if (ask.cancel) return CANCELLED;
  if (over) return "RESPONSE_SIZE_LIMIT_EXCEEDED";
  if (!reply.status) return *reply.code ? reply.code : "NETWORK_ERROR";
  if (reply.status != 200) return "HTTP_" + std::to_string(reply.status);  // these are never answered with another 2xx
  return "";
}

// ReplayPageAsync
std::string ask_page(NetClient& net, Ask& ask) {
  std::string url = online_source_url(ask.page.server) + "/replays?page=" + std::to_string(ask.page.page) + "&sort=" + (ask.by_score ? "score" : "recent"), body;
  if (!ask.category.empty()) url += "&categoryId=" + escaped(ask.category);
  const std::string error = get(net, ask, url, PAGE_LIMIT, &body);
  if (!error.empty()) return error;
  Json total, size, row[ROW_FIELDS];
  Fields fields, rows;
  bool listed = false;
  JsonReader in(json_source(body));
  if (in.type() != Json::OBJECT) return "API_JSON_INVALID";
  const bool read = in.object([&](const std::string& key) {
    if (key == "total") return in.scalar(&total);
    if (key == "pageSize") return in.scalar(&size);
    if (key != "items") return in.value(nullptr);
    listed = in.type() == Json::ARRAY;
    ask.items.clear();
    ask.page.skipped = 0;
    rows = Fields();
    if (!listed) return in.value(nullptr);
    return in.array([&] {
      if (!read_fields(in, ROW, ROW_FIELDS, row)) return false;
      OnlineReplay one;
      if (row_of(row, ask.page.server, rows, &one)) ask.items.push_back(one);
      else ++ask.page.skipped;
      return true;
    });
  });
  if (!read) return "API_JSON_INVALID";
  if (!listed) return "API_REPLAY_INVALID";
  ask.page.total = fields.number(total);
  ask.page.page_size = std::max(1, fields.small(size));
  if (!fields.error.empty()) return fields.error;
  if (!rows.error.empty()) return rows.error;
  ask.page.more = (long long)ask.page.page * ask.page.page_size < ask.page.total;
  ask.page.items = ask.items.data();
  ask.page.count = (int)ask.items.size();
  if (ask.page.skipped) net_log(("online: skipped " + std::to_string(ask.page.skipped) + " replay rows this version cannot read").c_str());
  return "";
}

// ReplayRecordAsync
std::string ask_record(NetClient& net, Ask& ask) {
  const OnlineReplay& want = ask.listed;
  std::string body;
  const std::string error = get(net, ask, online_source_url(want.server) + "/scores/" + want.score_id + "/replay", RECORD_LIMIT, &body);
  if (!error.empty()) return error == "HTTP_404" ? "REPLAY_NOT_FOUND" : error;
  static const char* const NAMES[] = {"id", "songId", "course", "side", "isLatest"};
  Json score[5];
  std::unique_ptr<Replay, void (*)(Replay*)> record(nullptr, replay_free);
  JsonReader in(json_source(body));
  if (in.type() != Json::OBJECT) return "API_JSON_INVALID";
  const bool read = in.object([&](const std::string& key) {
    if (key == "score") return read_fields(in, NAMES, 5, score);
    if (key != "replay") return in.value(nullptr);
    Replay* one;
    const bool whole = replay_read(in, &one);
    record.reset(one);
    return whole;
  });
  if (!read) return "API_JSON_INVALID";
  Fields fields;
  // As upstream stops at the first one that differs, a later one that is no text is not looked at.
  const auto same = [&](int field, const auto& equal) { return equal(fields.str(score[field])) && fields.error.empty(); };
  const bool about = same(0, [&](const std::string& id) { return id == want.score_id; }) && same(1, [&](const std::string& id) { return id == want.song_id; }) &&
                     same(2, [&](const std::string& course) { return online_course(course) == want.course; }) &&
                     same(3, [&](const std::string& side) { return side_of(side) == want.side; });
  if (!fields.error.empty()) return fields.error;
  if (!about) return "API_REPLAY_INVALID";
  if (!yes(score[4])) return "REPLAY_OUTDATED";
  if (!record) return "REPLAY_UNREADABLE";
  ask.record = record.release();
  return "";
}

// ReplayChartAsync, and what GhostSelectScene.PrepareAsync then asks of the song.
std::string ask_song(NetClient& net, Ask& ask) {
  const OnlineReplay& want = ask.listed;
  std::string body;
  const std::string error = get(net, ask, online_source_url(want.server) + "/charts/" + want.song_id + "?by=id", SONG_LIMIT, &body);
  if (!error.empty()) return error == "HTTP_404" ? "CHART_NOT_FOUND" : error;
  Json id, block[2];
  bool listed = false, there = false;
  JsonReader in(json_source(body));
  if (in.type() != Json::OBJECT) return "API_JSON_INVALID";
  const bool read = in.object([&](const std::string& key) {
    if (key == "id") return in.scalar(&id);
    if (key != "difficulties") return in.value(nullptr);
    listed = in.type() == Json::ARRAY;
    if (!listed) return in.value(nullptr);
    return in.array([&] {
      static const char* const NAMES[] = {"course", "side"};
      if (!read_fields(in, NAMES, 2, block)) return false;
      there = there || (online_course(block[0].text) == want.course && side_of(block[1].text) == want.side);
      return true;
    });
  });
  if (!read) return "API_JSON_INVALID";
  if (id.str() != want.song_id) return "API_ID_INVALID";
  if (!listed) return "API_DIFFICULTIES_INVALID";
  if (!online_read_song(body, want.server, &ask.song)) return "CHART_NOT_FOUND";
  return there ? "" : "REPLAY_OUTDATED";
}

void* main_loop(void*) {
  thread_be(PRIORITY_COVERS, CORE_HELPERS);
  std::unique_ptr<NetClient> net;
  int idle_ms = 0;
  for (;;) {
    Ask* line = nullptr;  // turned round: the first one first
    for (Ask* ask = waiting.exchange(nullptr); ask;) {
      Ask* const next = ask->next;
      ask->next = line;
      line = ask;
      ask = next;
    }
    while (Ask* const ask = line) {
      line = ask->next;
      std::string error = CANCELLED;
      if (!ask->cancel) {
        if (!net) net.reset(new NetClient);
        error = ask->kind == Ask::PAGE ? ask_page(*net, *ask) : ask->kind == Ask::RECORD ? ask_record(*net, *ask) : ask_song(*net, *ask);
      }
      answer(ask, error);
      release(ask);
      idle_ms = 0;
    }
    if (waiting.load()) continue;
    if (!leaving && idle_ms < LINGER_MS) {
      usleep(LOOK_MS * 1000);
      idle_ms += LOOK_MS;
      continue;
    }
    net.reset();
    resting = true;
    // One that came just now: its caller may not have seen this thread rest.
    if (!waiting.load() || !resting.exchange(false)) return nullptr;
  }
}

bool begin_thread() {
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, 512 * 1024);  // TLS wants more than the default
  const bool started = pthread_create(&thread, &attr, main_loop, nullptr) == 0;
  pthread_attr_destroy(&attr);
  return started;
}

Ask* begin(std::unique_ptr<Ask> made, int server) {
  Ask* const ask = made.release();
  mine.push_back(ask);
  if (server < 1 || server > 2 || !online_enabled() || !online_connected()) {
    answer(ask, "SERVER_NOT_CONNECTED");
    return ask;
  }
  ask->holders = 2;
  ask->next = waiting.load();
  while (!waiting.compare_exchange_weak(ask->next, ask)) {}
  if (!resting.exchange(false)) return ask;
  if (begun) pthread_join(thread, nullptr);  // it is on its last lines
  begun = begin_thread();
  if (!begun) {
    resting = true;
    for (Ask* one = waiting.exchange(nullptr); one;) {
      Ask* const next = one->next;
      answer(one, "NETWORK_ERROR");
      release(one);
      one = next;
    }
  }
  return ask;
}

bool good(const Ask* ask) { return online_replay_answered(ask) && ask->error.empty(); }

}  // namespace

extern "C" {

OnlineReplayAsk* online_replay_ask_page(int server, const char* category, int page, int by_score) {
  std::unique_ptr<Ask> ask(new Ask);
  ask->kind = Ask::PAGE;
  ask->page.server = server;
  ask->page.page = page;
  ask->category = category ? category : "";
  ask->by_score = by_score;
  return begin(std::move(ask), server);
}

OnlineReplayAsk* online_replay_ask_record(const OnlineReplay* listed) {
  std::unique_ptr<Ask> ask(new Ask);
  ask->kind = Ask::RECORD;
  ask->listed = *listed;
  return begin(std::move(ask), listed->server);
}

OnlineReplayAsk* online_replay_ask_song(const OnlineReplay* listed) {
  std::unique_ptr<Ask> ask(new Ask);
  ask->kind = Ask::SONG;
  ask->listed = *listed;
  return begin(std::move(ask), listed->server);
}

int online_replay_answered(const OnlineReplayAsk* ask) { return ask->answered.load(std::memory_order_acquire); }

const char* online_replay_error(const OnlineReplayAsk* ask) { return online_replay_answered(ask) ? ask->error.c_str() : ""; }

const OnlineReplayPage* online_replay_page(const OnlineReplayAsk* ask) { return good(ask) && ask->kind == Ask::PAGE ? &ask->page : nullptr; }

Replay* online_replay_take_record(OnlineReplayAsk* ask) {
  if (!good(ask)) return nullptr;
  Replay* const record = ask->record;
  ask->record = nullptr;
  return record;
}

const OtpvSongEntry* online_replay_song(const OnlineReplayAsk* ask) { return good(ask) && ask->kind == Ask::SONG ? &ask->song : nullptr; }

void online_replay_forget(OnlineReplayAsk* ask) {
  if (!ask) return;
  mine.erase(std::remove(mine.begin(), mine.end(), ask), mine.end());
  ask->cancel = true;
  release(ask);
}

void online_replays_stop(void) {
  for (Ask* ask : mine) ask->cancel = true;
  leaving = true;
  if (begun) pthread_join(thread, nullptr);
  begun = false;
  leaving = false;
}

}  // extern "C"
