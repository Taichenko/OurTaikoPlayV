// The site as site_rooms.cpp and a room meet it, in place of net.cpp: two players to sign in, their sessions, and where
// the room server is.
#ifndef ROOM_SITE_H
#define ROOM_SITE_H

#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "../src/net.h"
#include "../src/online.h"

static std::mutex site_mutex;
static std::vector<std::string> site_asked;  // every request for a room's sake: "GET <route>", "trade <who>"
static std::string site_logged, site_says = "{}", site_session_end = "0";
static int site_status = 200, trade_status = 200;
static std::atomic<int> site_waiting{0};
static std::atomic<bool> site_holds{false}, trade_holds{false};
static std::atomic<char> site_player{'d'};  // whose phone agrees to a sign-in
static const std::string ROOMS = "/api/v2/game/multiplay";

bool net_start(const std::string&) { return true; }
void net_stop() {}
void net_log(const char* line) {
  std::lock_guard<std::mutex> lock(site_mutex);
  site_logged += std::string(line) + "\n";
}
NetClient::NetClient() : handle_(nullptr) {}
NetClient::~NetClient() { (void)handle_; }

// What else a test's site has: 1 when it answered, the file's bytes in `body`.
[[maybe_unused]] static std::function<bool(const NetRequest&, NetReply*)> site_more;

static std::string session_of(char who) { return std::string(63, who) + site_session_end; }

NetReply NetClient::send(const NetRequest& r, const std::atomic<bool>& cancel) {
  NetReply out;
  const std::string site = "https://net.ourtaiko.org", tokens = "https://sso.ourtaiko.org/api/v1/game/tokens";
  const bool ours = r.url.find("/api/v2/game/multiplay") != std::string::npos || r.url.find("/api/v2/game/duo") != std::string::npos;
  if ((ours && site_holds) || (r.url == tokens && trade_holds)) {
    ++site_waiting;
    while (!cancel && (ours ? site_holds : trade_holds)) usleep(1000);
    --site_waiting;
  }
  if (cancel) return out;
  std::lock_guard<std::mutex> lock(site_mutex);
  out.status = 200;
  if (ours) {
    site_asked.push_back(r.method + " " + r.url.substr(site.size()) + (r.bearer.empty() ? "" : " with a session") + (r.body.empty() ? "" : " with a body"));
    out.status = site_status;
    out.timed_out = !site_status;
    if (site_status) out.body = site_says;
  } else if (r.url == "https://sso.ourtaiko.org/api/v1/game/account/device") {
    out.body = "{\"deviceCode\":\"" + std::string(64, '5') + "\",\"userCode\":\"ABCD2345\",\"expiresIn\":300,\"interval\":1}";
  } else if (r.url == "https://sso.ourtaiko.org/api/v1/game/account/device/token") {
    const char who = site_player;
    out.body = "{\"token\":\"" + std::string(64, who) + "\",\"user\":{\"id\":\"" + std::string(32, who) + "\",\"username\":\"u\",\"nickname\":\"N\"}}";
  } else if (r.url == tokens) {
    site_asked.push_back(std::string("trade ") + r.bearer[0]);
    out.status = trade_status;
    if (out.status == 200)
      out.body = "{\"accessToken\":\"" + session_of(r.bearer[0]) + "\",\"user\":{\"id\":\"" + std::string(32, r.bearer[0]) + "\",\"username\":\"u\",\"nickname\":\"N\"}}";
  } else if (!site_more || !site_more(r, &out)) {
    out.status = 404;
    out.body = "{}";
  }
  if (r.sink && out.status == 200) r.sink(out.body.data(), out.body.size()), out.body.clear();
  return out;
}

static bool wait_until(const std::function<bool()>& done, int ms = 9000) {
  for (int i = 0; i < ms; ++i, usleep(1000))
    if (done()) return true;
  return false;
}
static void site_answers(int status, const std::string& body) {
  std::lock_guard<std::mutex> lock(site_mutex);
  site_status = status, site_says = body;
}
static void trades_answer(int status, const char* end) {
  std::lock_guard<std::mutex> lock(site_mutex);
  trade_status = status, site_session_end = end;
}
// What was asked since the last time.
[[maybe_unused]] static std::vector<std::string> site_heard() {
  std::lock_guard<std::mutex> lock(site_mutex);
  std::vector<std::string> out;
  out.swap(site_asked);
  return out;
}
static bool sign_in(const std::string& name, int save = 0) {
  const auto state = [] { OnlineLogin l; online_login_state(&l); return l.state; };
  site_player = name == "katsu" ? 'c' : 'd';
  online_authorize();
  if (!wait_until([&] { return state() == ONLINE_LOGIN_AUTHORIZED; })) return false;
  online_sign_in(save);
  return wait_until([&] { return state() == ONLINE_LOGIN_DONE; });
}

#endif  // ROOM_SITE_H
