// The site's presence (presence.cpp): when a report is made and what is in it, by what upstream's PresenceTests expect of
// a clock and a site of its own; and the thread with online.cpp's sessions, against a site that lives in this file.
//   presence_test <empty folder>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "../src/json.h"
#include "../src/net.h"
#include "../src/online.h"
#include "../src/presence.h"

static int checks, failures;
#define CHECK(c)                                                     \
  do {                                                               \
    ++checks;                                                        \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } \
  } while (0)

static const std::string DON(32, 'd'), KATSU(32, 'c'), FRIEND(32, 'f'), OTHER(32, 'e'), CHART(32, '1'), DAN(32, '2');

static PresenceActivity doing(const char* kind, int hold = 0, const char* source = "", const std::string& chart = "", const std::string& dan = "",
                              const char* course = "", const char* mode = "") {
  PresenceActivity a = {};
  snprintf(a.kind, sizeof a.kind, "%s", kind);
  snprintf(a.source, sizeof a.source, "%s", source);
  snprintf(a.chart, sizeof a.chart, "%s", chart.c_str());
  snprintf(a.dan, sizeof a.dan, "%s", dan.c_str());
  snprintf(a.course, sizeof a.course, "%s", course);
  snprintf(a.mode, sizeof a.mode, "%s", mode);
  a.hold_sec = hold;
  return a;
}

static std::string came(const std::string& id, const char* name, const char* kind = "online", const char* avatar = "") {
  return "{\"userId\":\"" + id + "\",\"nickname\":" + json_quote(name) + ",\"avatarPath\":" + json_quote(avatar) + ",\"kind\":\"" + kind + "\"}";
}

// ---------------------------------------------------------------- by itself

struct Desk {  // one seat, and the site it reports at
  std::string who = DON, answer = "{\"interval\":30,\"cameOnline\":[]}", bearer = "b1", said;
  int status = 200;
  std::vector<std::string> bodies, left;
  std::function<void()> meanwhile;
  Presence presence{{[this] { return who; },
                     [this](const std::string& player, const std::string& body) {
                       CHECK(player == who);
                       bodies.push_back(body);
                       Presence::Reply r;
                       r.status = status;
                       r.bearer = bearer;
                       json_parse(answer, &r.json);
                       if (meanwhile) meanwhile();
                       return r;
                     },
                     [this](const std::string& session, const std::string& with) { left.push_back(session + " " + with); },
                     [this](const std::string& line) { said += line + "\n"; }},
                    "s1"};
  int reports() const { return (int)bodies.size(); }
};

static void bodies() {
  CHECK(Presence::body(doing("menu"), "s") == "{\"session\":\"s\",\"activity\":\"menu\"}");
  CHECK(Presence::body(doing("playing", 180, "fanmade", CHART, "", "Oni", "single"), "s") ==
        "{\"session\":\"s\",\"activity\":\"playing\",\"source\":\"fanmade\",\"chartId\":\"" + CHART + "\",\"course\":\"Oni\",\"mode\":\"single\",\"ttl\":180}");
  // a song of the player's own: nothing says which
  CHECK(Presence::body(doing("playing", 600, "", "", "", "Edit", "practice"), "s") ==
        "{\"session\":\"s\",\"activity\":\"playing\",\"course\":\"Edit\",\"mode\":\"practice\",\"ttl\":600}");
  CHECK(Presence::body(doing("result", 0, "", CHART), "s") == "{\"session\":\"s\",\"activity\":\"result\"}");
  CHECK(Presence::body(doing("result", 0, "fanmade", "not an id"), "s") == "{\"session\":\"s\",\"activity\":\"result\"}");
  CHECK(Presence::body(doing("dan", 900, "official", "", DAN), "s") ==
        "{\"session\":\"s\",\"activity\":\"dan\",\"source\":\"official\",\"danId\":\"" + DAN + "\",\"ttl\":900}");
  CHECK(Presence::body(doing("playing", 5000), "s").find("\"ttl\":1200}") != std::string::npos);
  CHECK(Presence::body(doing("playing", 3), "s").find("\"ttl\":30}") != std::string::npos);
}

static void when() {
  Desk d;
  const PresenceActivity menu = doing("menu"), select = doing("song_select"), play = doing("playing", 100);
  d.who = "";
  CHECK(d.presence.look(0, menu).empty() && !d.reports());  // a guest: nothing
  d.who = DON;
  d.presence.look(1, menu);
  CHECK(d.reports() == 1);
  d.presence.look(3, select);
  CHECK(d.reports() == 1);  // not within 5 s
  d.presence.look(6, select);
  CHECK(d.reports() == 2);
  d.presence.look(35.9, select);
  CHECK(d.reports() == 2);
  d.presence.look(36, select);
  CHECK(d.reports() == 3);  // the player is still there
  // the interval the site asks for, within bounds; what is no number leaves it
  d.answer = "{\"interval\":1}";
  d.presence.look(66, select);
  d.presence.look(75.9, select);
  CHECK(d.reports() == 4);
  d.answer = "{\"interval\":99999}";
  d.presence.look(76, select);
  CHECK(d.reports() == 5);
  d.answer = "{\"interval\":\"20\"}";
  d.presence.look(375.9, select);
  CHECK(d.reports() == 5);
  d.presence.look(376, select);
  CHECK(d.reports() == 6);
  d.presence.look(675.9, select);
  CHECK(d.reports() == 6);
  // a play's report holds: silence until 15 s before it runs out
  d.presence.look(676, play);
  CHECK(d.reports() == 7);
  d.presence.look(760.9, play);
  CHECK(d.reports() == 7);
  d.presence.look(761, play);
  CHECK(d.reports() == 8);
  CHECK(d.left.empty() && d.said == "presence: reported, menu\n");
}

static void failing() {
  for (const int status : {0, 401, 403, 429, 500}) {
    Desk d;
    const PresenceActivity menu = doing("menu"), select = doing("song_select");
    d.status = status;
    d.answer = "";
    d.presence.look(0, menu);
    d.presence.look(4.9, menu);
    CHECK(d.reports() == 1 && d.presence.failing());
    d.presence.look(5, menu);
    d.presence.look(10, menu);
    CHECK(d.reports() == 3);  // never heard: again and again
    d.status = 200;
    d.presence.look(15, menu);
    CHECK(d.reports() == 4 && !d.presence.failing());
    d.status = status;
    d.presence.look(45, menu);
    d.presence.look(74.9, menu);
    CHECK(d.reports() == 5);  // heard before: after the interval
    d.presence.look(75, menu);
    d.presence.look(80, select);
    d.presence.look(85, select);
    CHECK(d.reports() == 8);
    char line[80];
    snprintf(line, sizeof line, "not reported (%d), trying again\n", status);
    CHECK(d.said == std::string("presence: ") + line + "presence: reported, menu\npresence: " + line);  // once each
    d.who = "";
    d.presence.look(90, select);
    CHECK(d.left.size() == (status == 401 ? 0u : 1u));  // the session that was refused speaks for nobody
  }
  {  // a site from before presence: not asked again for this player
    Desk d;
    d.status = 404;
    d.presence.look(0, doing("menu"));
    d.presence.look(1000, doing("song_select"));
    CHECK(d.reports() == 1 && d.said == "presence: the site does not know of it\n");
    d.who = KATSU;
    d.presence.look(1001, doing("song_select"));
    CHECK(d.reports() == 2 && d.left.empty());
  }
  {  // refused: it counts as said
    Desk d;
    d.status = 400;
    d.presence.look(0, doing("menu"));
    d.presence.look(10, doing("menu"));
    CHECK(d.reports() == 1);
    d.presence.look(30, doing("menu"));
    CHECK(d.reports() == 2);
    d.presence.look(35, doing("song_select"));
    CHECK(d.reports() == 3 && d.said == "presence: the site refused the report of menu\n");
  }
}

static void friends() {
  Desk d;
  const PresenceActivity menu = doing("menu");
  double now = 0;
  const auto told = [&](const std::string& list) {
    d.answer = "{\"interval\":10,\"cameOnline\":" + list + "}";
    return d.presence.look(now += 30, menu);
  };
  std::vector<Presence::Friend> f = told("[" + came(FRIEND, "かっちゃん", "game", "sso/avatars/k.webp") + "," + came(OTHER, "", "later") + "]");
  CHECK(f.size() == 2 && f[0].id == FRIEND && f[0].name == "かっちゃん" && f[0].game && f[0].avatar == "sso/avatars/k.webp" && !f[1].game && f[1].name.empty());
  CHECK(told("[" + came(FRIEND, "k") + "]").empty());        // 30 s later: told of a moment ago
  CHECK(told("[" + came(FRIEND, "k") + "]").size() == 1);    // 60 s
  CHECK(told("[" + came(DON, "me") + "]").empty());          // the player
  now += 100;
  CHECK(told("[" + came(FRIEND, "k") + "," + came(FRIEND, "k") + "]").size() == 1);
  CHECK(d.said == "presence: reported, menu\npresence: 2 came\npresence: 1 came\npresence: 1 came\n");  // no names
  now += 100;
  for (const char* bad : {"../k.webp", "/k.webp", "https://evil.example/k", "a//b", "a b", "a?b", "a%2fb", "a/", "a\\b"}) {
    f = told("[" + came(FRIEND, "k", "online", bad) + "]");
    CHECK(f.size() == 1 && f[0].avatar.empty());
    now += 60;
  }
  // broken ones: nobody came, and the report counts
  const int before = d.reports();
  for (const char* bad : {"", "{", "[]", "null", "7", "{\"cameOnline\":{}}", "{\"interval\":null,\"cameOnline\":[null,1,\"x\",[],{}]}",
                          "{\"cameOnline\":[{\"userId\":7},{\"userId\":\"short\"},{\"userId\":\"GGGGGGGGGGGGGGGGGGGGGGGGGGGGGGGG\"}]}"}) {
    d.answer = bad;
    CHECK(d.presence.look(now += 30, menu).empty());
  }
  CHECK(d.reports() == before + 8 && !d.presence.failing());
  now += 100;
  d.answer = "{\"cameOnline\":[{\"userId\":\"" + FRIEND + "\",\"nickname\":3,\"avatarPath\":[],\"kind\":{}}]}";
  f = d.presence.look(now, menu);
  CHECK(f.size() == 1 && f[0].name.empty() && f[0].avatar.empty() && !f[0].game);
}

static void leaving() {
  {
    Desk d;
    d.presence.look(0, doing("menu"));
    d.who = "";
    d.presence.look(1, doing("menu"));
    d.presence.look(2, doing("menu"));
    CHECK(d.reports() == 1 && d.left == std::vector<std::string>{"s1 b1"});  // once
    d.who = KATSU;
    d.bearer = "b2";
    d.presence.look(3, doing("menu"));  // at once: the gap was the other's
    CHECK(d.reports() == 2);
    d.presence.leave();
    CHECK(d.left.size() == 2 && d.left[1] == "s1 b2");
    d.presence.leave();
    CHECK(d.left.size() == 2);
  }
  {  // another account sits down while the site answers
    Desk d;
    d.answer = "{\"interval\":300,\"cameOnline\":[" + came(FRIEND, "k") + "]}";
    d.meanwhile = [&] { d.who = KATSU; };
    CHECK(d.presence.look(0, doing("menu")).empty());  // was the other's friend
    d.meanwhile = nullptr;
    d.bearer = "b2";
    CHECK(d.presence.look(0.25, doing("menu")).size() == 1);
    CHECK(d.reports() == 2 && d.left == std::vector<std::string>{"s1 b1"});
  }
  {  // never heard of, nothing to take back
    Desk d;
    d.status = 0;
    d.presence.look(0, doing("menu"));
    d.presence.leave();
    CHECK(d.left.empty());
  }
}

// ---------------------------------------------------------------- the thread, with online.cpp's sessions

static const std::string SITE = "https://net.ourtaiko.org", ROUTE = SITE + "/api/v2/game/presence";
static std::mutex site_mutex;
static std::vector<std::string> asked;  // "METHOD bearer body or query" of the presence alone
static std::string answer = "{\"interval\":10,\"cameOnline\":[]}", logged;
static std::atomic<int> generation{0}, holding{0}, trades{0};
static std::atomic<bool> hold{false}, down{false}, missing{false};
static std::atomic<char> player{'d'};  // whose phone agrees to a sign-in

bool net_start(const std::string&) { return true; }
void net_stop() {}
void net_log(const char* line) {
  std::lock_guard<std::mutex> lock(site_mutex);
  logged += std::string(line) + "\n";
}
NetClient::NetClient() : handle_(nullptr) {}
NetClient::~NetClient() { (void)handle_; }

static std::string gzip(const std::string& data) {
  z_stream z = {};
  deflateInit2(&z, 6, Z_DEFLATED, 31, 8, Z_DEFAULT_STRATEGY);
  std::string out(deflateBound(&z, data.size()) + 32, 0);
  z.next_in = (Bytef*)data.data();
  z.avail_in = (uInt)data.size();
  z.next_out = (Bytef*)&out[0];
  z.avail_out = (uInt)out.size();
  deflate(&z, Z_FINISH);
  out.resize(z.total_out);
  deflateEnd(&z);
  return out;
}

// An account's token and its session, which has another end with each generation.
static std::string token_of(char who) { return std::string(64, who); }
static std::string session_of(char who) { return std::string(63, who) + (char)('0' + generation); }

NetReply NetClient::send(const NetRequest& r, const std::atomic<bool>& cancel) {
  NetReply out;
  if (cancel || down) return out;
  const bool ours = r.url.compare(0, ROUTE.size(), ROUTE) == 0;
  if (ours && r.method == "PUT" && hold) {
    ++holding;
    while (hold && !cancel) usleep(1000);
    --holding;
    if (cancel) return out;
  }
  std::lock_guard<std::mutex> lock(site_mutex);
  out.status = 200;
  if (ours) {
    asked.push_back(r.method + " " + r.bearer.substr(0, 1) + " " + (r.method == "PUT" ? r.body : r.url.substr(ROUTE.size())));
    const char who = r.bearer.empty() ? '?' : r.bearer[0];
    if (missing) out.status = 404;
    else if (r.bearer != session_of(who)) out.status = 401;
    else out.body = answer;
  } else if (r.url == "https://sso.ourtaiko.org/api/v1/game/account/device") {
    out.body = "{\"deviceCode\":\"" + std::string(64, '5') + "\",\"userCode\":\"ABCD2345\",\"expiresIn\":300,\"interval\":1}";
  } else if (r.url == "https://sso.ourtaiko.org/api/v1/game/account/device/token") {
    const char who = player;
    out.body = "{\"token\":\"" + token_of(who) + "\",\"user\":{\"id\":\"" + std::string(32, who) + "\",\"username\":\"" + who + "\",\"nickname\":\"N\"}}";
  } else if (r.url == "https://sso.ourtaiko.org/api/v1/game/tokens") {
    ++trades;
    out.body = "{\"accessToken\":\"" + session_of(r.bearer[0]) + "\",\"user\":{\"id\":\"" + std::string(32, r.bearer[0]) + "\",\"username\":\"u\",\"nickname\":\"N\"}}";
  } else if (r.url == SITE + "/api/v2/game/sources?parts=catalog,dans") {
    out.body = gzip("{\"sources\":[{\"id\":\"fanmade\",\"name\":\"Fanmade\",\"catalog\":{\"categories\":[{\"id\":\"pop\",\"title\":\"Pop\",\"titleTranslations\":{},\"genre\":\"J-POP\"}],"
                    "\"charts\":[{\"id\":\"" + CHART + "\",\"numberId\":1,\"title\":\"One\",\"subtitle\":\"\",\"maker\":\"\",\"titleTranslations\":{},\"subtitleTranslations\":{},\"bpm\":240,"
                    "\"offset\":0,\"demoStart\":0,\"audioHash\":\"" + std::string(64, 'a') + "\",\"categoryIds\":[\"pop\"],\"difficulties\":[{\"id\":1,\"chartHash\":\"v2:" + std::string(64, 'e') +
                    "\",\"course\":\"Oni\",\"side\":\"single\",\"level\":7,\"maker\":\"\",\"branching\":false}]}],\"playlists\":[],\"genreFrame\":10}}]}");
  } else if (r.url == SITE + "/api/v2/distribution/source") {
    out.body = "{\"baseUrl\":\"https://mirror.example/\"}";
  } else if (r.url == "https://mirror.example/sso/avatars/k.webp") {
    out.body = "a picture";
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

template <class F>
static bool wait_until(F done, int ms = 9000) {
  for (int i = 0; i < ms; ++i) {
    if (done()) return true;
    usleep(1000);
  }
  return false;
}
static std::vector<std::string> heard(const std::string& start) {
  std::lock_guard<std::mutex> lock(site_mutex);
  std::vector<std::string> out;
  for (const std::string& line : asked)
    if (line.compare(0, start.size(), start) == 0) out.push_back(line);
  return out;
}
static size_t times(const std::string& start) { return heard(start).size(); }
static void now_answers(const std::string& text) {
  std::lock_guard<std::mutex> lock(site_mutex);
  answer = text;
}
static void forget_all() {
  std::lock_guard<std::mutex> lock(site_mutex);
  asked.clear();
  logged.clear();
}
static void sign_in(const std::string& name) {
  const auto state = [] { OnlineLogin l; online_login_state(&l); return l.state; };
  player = name == "katsu" ? 'c' : 'd';
  online_authorize();
  CHECK(wait_until([&] { return state() == ONLINE_LOGIN_AUTHORIZED; }));
  online_sign_in(1);
  CHECK(wait_until([&] { return state() == ONLINE_LOGIN_DONE; }));
}
static void thread(const std::string& dir) {
  const auto start = [&] { return online_start(dir.c_str(), "", "", "device secret") && wait_until([] { return online_connected() != 0; }); };
  PresenceNews news;
  if (!start()) {
    CHECK(!"the site lists its songs");
    return;
  }
  usleep(400000);
  CHECK(!times("") && !presence_take(&news));  // a guest is nobody to speak for

  std::string longest;
  for (int i = 0; i < 100; ++i) longest += "鼓";
  now_answers("{\"interval\":10,\"cameOnline\":[" + came(FRIEND, ("a\nb" + longest).c_str(), "game", "sso/avatars/k.webp") + "]}");
  sign_in("don");
  CHECK(wait_until([] { return times("PUT") == 1; }));
  if (!times("PUT")) return;
  const std::string first = heard("PUT")[0], session = first.substr(18, 32);
  CHECK(first == "PUT d {\"session\":\"" + session + "\",\"activity\":\"menu\"}" && session.find_first_not_of("0123456789abcdef") == std::string::npos);
  CHECK(wait_until([&] { return presence_take(&news) != 0; }));
  CHECK(news.id == FRIEND && news.game && !news.picture[0] && !strncmp(news.name, "ab鼓鼓", 8) && strlen(news.name) == 125);  // whole characters
  CHECK(wait_until([&] { return presence_take(&news) != 0; }) && news.id == FRIEND && strstr(news.picture, "/online/avatar-") && !access(news.picture, R_OK));
  CHECK(!presence_take(&news));

  // the session ran out: another one, and the report again
  now_answers("{\"interval\":10,\"cameOnline\":[]}");
  ++generation;
  const int traded = trades;
  const PresenceActivity select = doing("song_select");
  presence_set(&select);
  CHECK(wait_until([] { return times("PUT") == 3; }));
  CHECK(trades == traded + 1 && heard("PUT")[2] == "PUT d {\"session\":\"" + session + "\",\"activity\":\"song_select\"}");

  // signed out: the site is told, once, with the session that was
  online_use_guest();
  CHECK(wait_until([] { return times("DELETE") == 1; }) && heard("DELETE")[0] == "DELETE d ?session=" + session);

  // another account while the site answers the first one's report
  now_answers("{\"interval\":10,\"cameOnline\":[" + came(OTHER, "late") + "]}");
  hold = true;
  forget_all();
  sign_in("don");
  CHECK(wait_until([] { return holding == 1; }));
  sign_in("katsu");
  hold = false;
  CHECK(wait_until([] { return times("PUT") >= 2; }) && heard("")[0].compare(0, 5, "PUT d") == 0);
  const std::vector<std::string> order = heard("");
  CHECK(order.size() == 3 && order[1].compare(0, 8, "DELETE d") == 0 && order[2].compare(0, 5, "PUT c") == 0);
  CHECK(wait_until([&] { return presence_take(&news) != 0; }) && news.id == OTHER);  // hers, told once
  usleep(300000);
  CHECK(!presence_take(&news));

  // the game ends while a report is on its way: it is given up, and the site still told
  hold = true;
  const PresenceActivity menu = doing("menu");
  presence_set(&menu);
  CHECK(wait_until([] { return holding == 1; }));
  const auto since = std::chrono::steady_clock::now();
  online_stop();
  CHECK(std::chrono::steady_clock::now() - since < std::chrono::milliseconds(1500) && holding == 0);
  CHECK(times("DELETE c") == 1 && heard("").back().compare(0, 8, "DELETE c") == 0);
  hold = false;
  CHECK(!presence_take(&news));

  // a site from before presence
  forget_all();
  missing = true;
  CHECK(start());
  sign_in("don");
  CHECK(wait_until([] { return times("PUT") == 1; }));
  usleep(5600000);
  CHECK(times("PUT") == 1);
  missing = false;
  down = true;
  online_stop();
  down = false;
  CHECK(!times("DELETE"));
  std::lock_guard<std::mutex> lock(site_mutex);
  CHECK(logged.find("presence: the site does not know of it\n") != std::string::npos);
  CHECK(logged.find("late") == std::string::npos && logged.find(DON) == std::string::npos && logged.find(session_of('d')) == std::string::npos);
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  setvbuf(stdout, nullptr, _IOLBF, BUFSIZ);
  bodies();
  when();
  failing();
  friends();
  leaving();
  thread(argv[1]);
  printf("presence_test: %d checks, %d failed\n", checks, failures);
  return failures != 0;
}
