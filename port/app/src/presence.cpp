#include "presence.h"

#include <pthread.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <mutex>

#include "threads_vita.h"

namespace {

const char ROUTE[] = "/api/v2/game/presence";
const int DEFAULT_INTERVAL = 30, MIN_INTERVAL = 10, MAX_INTERVAL = 300;  // seconds
const int MIN_HOLD = 30, MAX_HOLD = 1200;  // the site's bounds of a report's "ttl"
const double MIN_GAP = 5;                  // between two reports
const double HOLD_MARGIN = 15;             // so long before a report runs out it is made again
const double REPEAT = 60;                  // a friend told of twice within it is passed on once
const size_t NEWS = 64, ANSWER_LIMIT = 256 << 10;

bool is_id(const std::string& s) { return s.size() == 32 && s.find_first_not_of("0123456789abcdef") == std::string::npos; }

// Distribution.ValidPath
bool is_path(const std::string& path) {
  if (path.empty() || path.size() > 1024 || path[0] == '/') return false;
  for (unsigned char c : path)
    if (c <= ' ' || c == 0x7f || strchr("?#\\%:", c)) return false;
  for (size_t from = 0; from <= path.size();) {
    const size_t to = std::min(path.find('/', from), path.size());
    const std::string part = path.substr(from, to - from);
    if (part.empty() || part == "." || part == "..") return false;
    from = to + 1;
  }
  return true;
}

template <size_t N>
void put(char (&out)[N], const std::string& text) {
  size_t n = 0;
  for (size_t i = 0; i < text.size();) {
    const unsigned char c = (unsigned char)text[i];
    const size_t more = c < 0xC0 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;  // whole characters
    if (i + more > text.size() || n + more > N - 1) break;
    if (c >= ' ' && c != 0x7f) memcpy(out + n, &text[i], more), n += more;  // one line
    i += more;
  }
  out[n] = 0;
}

bool same(const PresenceActivity& a, const PresenceActivity& b) {
  return !strcmp(a.kind, b.kind) && !strcmp(a.source, b.source) && !strcmp(a.chart, b.chart) && !strcmp(a.dan, b.dan) &&
         !strcmp(a.course, b.course) && !strcmp(a.mode, b.mode) && a.hold_sec == b.hold_sec;
}

int hold_of(const PresenceActivity& a) { return a.hold_sec <= 0 ? 0 : std::max(MIN_HOLD, std::min(MAX_HOLD, a.hold_sec)); }

}  // namespace

// The site refuses a field it does not know, an id that is not one of its own, and one without its source. A song of
// the player's own folder has neither: nothing of it leaves the console.
std::string Presence::body(const PresenceActivity& a, const std::string& session) {
  std::string out = "{\"session\":" + json_quote(session) + ",\"activity\":" + json_quote(a.kind[0] ? a.kind : "menu");
  const auto field = [&](const char* name, const char* value) {
    if (*value) out += std::string(",\"") + name + "\":" + json_quote(value);
  };
  const bool chart = a.source[0] && is_id(a.chart), dan = a.source[0] && is_id(a.dan);
  if (chart || dan) field("source", a.source);
  if (chart) field("chartId", a.chart);
  if (dan) field("danId", a.dan);
  field("course", a.course);
  field("mode", a.mode);
  if (hold_of(a)) out += ",\"ttl\":" + std::to_string(hold_of(a));
  return out + "}";
}

bool Presence::due(double now, const PresenceActivity& activity) const {
  const double since = now - at_;
  if (since < MIN_GAP) return false;
  if (!has_reported_ || !same(reported_, activity)) return true;
  const int hold = hold_of(reported_);
  return hold ? since >= hold - HOLD_MARGIN : since >= interval_;
}

void Presence::say(Said said, const std::string& line) {
  if (said != said_) site_.log("presence: " + line);
  said_ = said;
}

void Presence::leave() {
  if (has_reported_ && said_ != UNSUPPORTED && !bearer_.empty()) site_.leave(session_, bearer_);
  player_.clear();
  bearer_.clear();
  has_reported_ = false;
  at_ = -1e12;
  interval_ = DEFAULT_INTERVAL;
  said_ = NOTHING;
}

std::vector<Presence::Friend> Presence::told(double now, const Json& came) {
  std::vector<Friend> out;
  for (auto it = told_.begin(); it != told_.end();) it = now - it->second < REPEAT ? std::next(it) : told_.erase(it);
  for (const Json& entry : came.items) {
    const std::string& id = entry["userId"].text;
    if (!is_id(id) || id == player_ || told_.count(id)) continue;
    told_[id] = now;
    Friend f;
    f.id = id;
    f.name = entry["nickname"].type == Json::STRING ? entry["nickname"].text : "";
    f.game = entry["kind"].text == "game";  // a kind of a later site is as the website's
    if (is_path(entry["avatarPath"].text)) f.avatar = entry["avatarPath"].text;
    out.push_back(std::move(f));
  }
  return out;
}

std::vector<Presence::Friend> Presence::look(double now, const PresenceActivity& activity) {
  const std::string who = site_.player();
  if (who != player_) {
    leave();
    player_ = who;
  }
  if (player_.empty() || said_ == UNSUPPORTED || !due(now, activity)) return {};
  at_ = now;
  const Reply reply = site_.report(player_, body(activity, session_));
  if (!reply.bearer.empty()) bearer_ = reply.status == 401 ? "" : reply.bearer;
  const bool said = reply.status >= 200 && reply.status < 300;
  // One that was refused counts as said until something changes: it would be refused again.
  if (said || reply.status == 400) {
    reported_ = activity;
    has_reported_ = true;
  }
  if (site_.player() != player_) return {};  // somebody else by now, which the next look sees to
  if (!said) {
    if (reply.status == 404) say(UNSUPPORTED, "the site does not know of it");
    else if (reply.status == 400) say(REFUSED, std::string("the site refused the report of ") + activity.kind);
    else say(FAILED, "not reported (" + std::to_string(reply.status) + "), trying again");
    return {};
  }
  say(REPORTED, std::string("reported, ") + activity.kind);
  const Json& interval = reply.json["interval"];
  if (interval.is_number()) interval_ = (int)std::max((double)MIN_INTERVAL, std::min((double)MAX_INTERVAL, interval.number));
  std::vector<Friend> came = told(now, reply.json["cameOnline"]);
  if (!came.empty()) site_.log("presence: " + std::to_string(came.size()) + " came");
  return came;
}

// ---------------------------------------------------------------- the thread

namespace {

struct {
  std::mutex mutex;  // of the next two; there is no condition: nobody waits for anything here
  PresenceActivity activity = {"menu", "", "", "", "", "", 0};
  std::deque<PresenceNews> news;
  std::atomic<bool> any{false};  // there are news: the game's thread asks every frame
  std::atomic<bool> stop{false};
  bool running = false;  // the worker's, and once that is gone the game's
  pthread_t thread;
} shared;

const int LOOK_MS = 250, LEAVE_SEC = 2;

void tell(const PresenceNews& one) {
  std::lock_guard<std::mutex> lock(shared.mutex);
  if (shared.news.size() >= NEWS) shared.news.pop_front();
  shared.news.push_back(one);
  shared.any = true;
}

std::string new_session() {
  std::string bytes = net_random(16);
  if (bytes.size() != 16) {
    NetHash hash;
    const long long now[2] = {(long long)time(nullptr), (long long)std::chrono::steady_clock::now().time_since_epoch().count()};
    hash.add(now, sizeof now);
    bytes = hash.digest().substr(0, 16);
  }
  std::string out;
  char two[3];
  for (unsigned char c : bytes) out += (snprintf(two, sizeof two, "%02x", c), two);
  return out;
}

void* presence_main(void*) {
  thread_be(PRIORITY_IDLE, CORE_HELPERS);
  NetClient net;
  Presence::Site site;
  site.player = online_player;
  site.log = [](const std::string& line) { net_log(line.c_str()); };
  site.report = [&](const std::string& player, const std::string& body) {
    NetRequest request;
    request.url = online_site() + ROUTE;
    request.method = "PUT";
    request.body = body;
    request.limit = ANSWER_LIMIT;
    return online_authorized(net, request, player);
  };
  site.leave = [&](const std::string& session, const std::string& bearer) {
    // Also as the game ends, when everything else is cancelled: a moment for it, and no more.
    static const std::atomic<bool> never{false};
    NetRequest request;
    request.url = online_site() + ROUTE + "?session=" + session;
    request.method = "DELETE";
    request.bearer = bearer;
    request.timeout_sec = LEAVE_SEC;
    const bool was = net.quiet;
    net.quiet = true;  // where it is not heard, the report runs out by itself
    net.send(request, never);
    net.quiet = was;
  };
  Presence presence(site, new_session());
  while (!shared.stop) {
    PresenceActivity activity;
    {
      std::lock_guard<std::mutex> lock(shared.mutex);
      activity = shared.activity;
    }
    net.quiet = presence.failing();
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const std::vector<Presence::Friend> came = presence.look(now, activity);
    for (const Presence::Friend& f : came) {
      PresenceNews one = {};
      put(one.id, f.id);
      put(one.name, f.name);
      one.game = f.game;
      tell(one);
    }
    net.quiet = false;
    for (const Presence::Friend& f : came) {
      if (f.avatar.empty() || shared.stop || online_player() != presence.player()) continue;
      PresenceNews one = {};
      put(one.id, f.id);
      put(one.picture, online_avatar(net, ONLINE_DISTRIBUTION + f.avatar, shared.stop));
      if (one.picture[0]) tell(one);
    }
    if (!shared.stop) usleep(LOOK_MS * 1000);
  }
  presence.leave();
  return nullptr;
}

}  // namespace

extern "C" {

void presence_prepare(void) { sync_make(shared.mutex.native_handle(), nullptr); }

void presence_begin(void) {
  if (shared.running) return;
  shared.stop = false;
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, 512 * 1024);  // TLS and the JSON reader want more than the default
  shared.running = pthread_create(&shared.thread, &attr, presence_main, nullptr) == 0;
  pthread_attr_destroy(&attr);
}

void presence_set(const PresenceActivity* activity) {
  std::lock_guard<std::mutex> lock(shared.mutex);
  shared.activity = *activity;
}

int presence_take(PresenceNews* out) {
  if (!shared.any) return 0;
  std::lock_guard<std::mutex> lock(shared.mutex);
  if (shared.news.empty()) return 0;
  *out = shared.news.front();
  shared.news.pop_front();
  shared.any = !shared.news.empty();
  return 1;
}

void presence_stop(void) {
  if (shared.running) {
    shared.stop = true;
    pthread_join(shared.thread, nullptr);
    shared.running = false;
  }
  std::lock_guard<std::mutex> lock(shared.mutex);
  shared.news.clear();
  shared.any = false;
}

}  // extern "C"
