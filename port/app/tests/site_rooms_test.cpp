// Where the site's room servers are and with whose session one signs in there (site_rooms.cpp), by what upstream's
// SiteRooms.cs does; and a room's session with the site's own services, up to the stream, which this game has none of.
//   site_rooms_test <empty folder>
#include "../src/site_rooms.h"

#include <chrono>
#include <cstring>
#include <thread>

#include "../src/multi.h"
#include "multi_rooms.h"
#include "room_site.h"

static int checks, failures;
#define CHECK(c)                                                     \
  do {                                                               \
    ++checks;                                                        \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } \
  } while (0)

typedef std::vector<std::string> Heard;
static std::atomic<bool> cancel{false};
static const std::string DON(32, 'd'), KATSU(32, 'c');

static void where() {
  const struct { int status; std::string body; const char* code; const char* url; int protocol; } CASES[] = {
      // what the site really says, by the reading of 2026-12-25
      {200, "{\"url\":\"https://net.ourtaiko.org\",\"protocol\":1,\"maxProtocol\":2,\"maxMembers\":5}", "", "https://net.ourtaiko.org", 2},
      {200, "{\"url\":\" https://h.example:8443// \",\"protocol\":2}", "", "https://h.example:8443", 2},
      {200, "{\"url\":\"https://h\"}", "", "https://h", 1},                                     // from before versions
      {200, "{\"url\":\"https://h\",\"protocol\":1,\"maxProtocol\":1}", "", "https://h", 1},     // an older server
      {200, "{\"url\":\"https://h\",\"protocol\":1,\"maxProtocol\":9}", "", "https://h", 2},     // a newer one that still knows ours
      {200, "{\"url\":\"https://h\",\"protocol\":\"9\",\"maxProtocol\":1.5}", "", "https://h", 1},
      {200, "{\"url\":\"https://h\",\"protocol\":0,\"maxProtocol\":0}", "", "https://h", 1},
      {200, "{\"url\":\"https://h\",\"protocol\":3,\"maxProtocol\":4}", "UPDATE_REQUIRED", "", 0},
      {200, "{\"url\":\"\",\"protocol\":3}", "NOT_AVAILABLE", "", 0},
      {200, "{\"url\":null}", "NOT_AVAILABLE", "", 0},
      {200, "{}", "NOT_AVAILABLE", "", 0},
      {404, "{}", "NOT_AVAILABLE", "", 0},
      {500, "{\"url\":\"https://h\"}", "SERVER_UNREACHABLE", "", 0},
      {401, "", "SERVER_UNREACHABLE", "", 0},
      {301, "", "SERVER_UNREACHABLE", "", 0},
      {0, "", "SERVER_UNREACHABLE", "", 0},  // no answer in time
      {200, "", "SERVER_UNREACHABLE", "", 0},
      {200, "{\"url\":\"https://h\"", "SERVER_UNREACHABLE", "", 0},
      {200, "<html>", "SERVER_UNREACHABLE", "", 0},
      {200, "[{\"url\":\"https://h\"}]", "SERVER_UNREACHABLE", "", 0},
      {200, "null", "SERVER_UNREACHABLE", "", 0},
  };
  for (const auto& c : CASES) {
    RoomServer found;
    site_answers(c.status, c.body);
    const std::string code = rooms_find(ROOMS, 2, cancel, &found);
    ++checks;
    if (code != c.code || found.url != c.url || found.protocol != c.protocol)
      ++failures, printf("%d %s: \"%s\" \"%s\" %d\n", c.status, c.body.c_str(), code.c_str(), found.url.c_str(), found.protocol);
    CHECK(site_heard() == Heard{"GET " + ROOMS});
  }
  // remote play's, by its own version, with what else it says
  RoomServer duo;
  site_answers(200, "{\"url\":\"https://d\",\"protocol\":1,\"region\":\"x\"}");
  CHECK(rooms_find("/api/v2/game/duo", 1, cancel, &duo).empty() && duo.protocol == 1 && duo.reply["region"].text == "x" && site_heard() == Heard{"GET /api/v2/game/duo"});
  site_answers(200, "{\"url\":\"https://d\",\"protocol\":2}");
  CHECK(rooms_find("/api/v2/game/duo", 1, cancel, &duo) == "UPDATE_REQUIRED");
  // given up
  site_holds = true;
  std::string code;
  std::thread asks([&] { code = rooms_find(ROOMS, 2, cancel, &duo); });
  CHECK(wait_until([] { return site_waiting == 1; }));
  cancel = true;
  asks.join();
  CHECK(code == "SERVER_UNREACHABLE");
  cancel = site_holds = false;
  site_heard();
}

static void songs() {
  CHECK(rooms_server_of("fanmade") == 1 && rooms_server_of("official") == 2 && !rooms_server_of("") && !rooms_server_of("Official") && !rooms_server_of("x"));
  CHECK(!strcmp(rooms_source_of(1), "fanmade") && !strcmp(rooms_source_of(2), "official") && !*rooms_source_of(0) && !*rooms_source_of(-1) && !*rooms_source_of(3));
  OtpvSongEntry song;
  CHECK(rooms_song("official", CHART, chart_json(CHART), &song).empty() && song.server == 2 && song.online_id == CHART && song.num_courses == 2 && !song.search);
  CHECK(rooms_song("official", RIVAL, chart_json(CHART), &song) == "CHART_NOT_FOUND" && rooms_song("mine", CHART, chart_json(CHART), &song) == "SOURCE_UNKNOWN");
  // cut anywhere, it is none
  const std::string whole = chart_json(CHART);
  for (size_t n = 0; n < whole.size(); ++n) CHECK(rooms_song("official", CHART, whole.substr(0, n), &song) == "CHART_NOT_FOUND");
}

static void whose() {
  std::string session;
  CHECK(rooms_player().empty() && rooms_session("", false, cancel, &session) == "SIGN_IN_REQUIRED" && !multi_signed_in());
  CHECK(rooms_session(DON, false, cancel, &session) == "SIGN_IN_REQUIRED" && site_heard().empty());
  CHECK(sign_in("don") && rooms_player() == DON && multi_signed_in());
  site_heard();
  // the one there is; another when it was refused; and that one from then on
  CHECK(rooms_session(DON, false, cancel, &session).empty() && session == session_of('d') && site_heard().empty());
  trades_answer(200, "1");
  CHECK(rooms_session(DON, true, cancel, &session).empty() && session == session_of('d') && session.back() == '1' && site_heard() == Heard{"trade d"});
  CHECK(rooms_session(DON, false, cancel, &session).empty() && session.back() == '1' && site_heard().empty());
  CHECK(rooms_session(KATSU, false, cancel, &session) == "SIGN_IN_REQUIRED" && site_heard().empty());
  // the site does not answer, or not well: it stays signed in
  for (const int status : {0, 500, 403}) {
    trades_answer(status, "2");
    CHECK(rooms_session(DON, true, cancel, &session) == (status == 403 ? "AUTH_REQUIRED" : "AUTH_UNAVAILABLE") && rooms_player() == DON && site_heard().size() == 1);
  }
  trades_answer(200, "?");  // no session, by its look
  CHECK(rooms_session(DON, true, cancel, &session) == "AUTH_REQUIRED" && rooms_player() == DON);
  // another account while the site is asked: the session is not for that one
  trades_answer(200, "3");
  trade_holds = true;
  std::string late, code;
  std::thread asks([&] { code = rooms_session(DON, true, cancel, &late); });
  CHECK(wait_until([] { return site_waiting == 1; }));
  online_use_guest();
  trade_holds = false;
  asks.join();
  CHECK(code == "SIGN_IN_REQUIRED" && rooms_player().empty());
  // the account itself is no longer good
  CHECK(sign_in("don"));
  trades_answer(401, "4");
  CHECK(rooms_session(DON, true, cancel, &session) == "AUTH_REQUIRED" && rooms_player().empty() && !multi_signed_in());
  CHECK(rooms_session(DON, false, cancel, &session) == "SIGN_IN_REQUIRED");
  trades_answer(200, "5");
}

static bool ends(const char* code) {
  return wait_until([] { return multi_look()->status == MULTI_OUT; }) && !multi_look()->had_room && !strcmp(multi_look()->code, code);
}

static void a_room(const std::string& dir) {
  site_heard();
  site_answers(200, "{\"url\":\"http://127.0.0.1:1\",\"protocol\":1,\"maxProtocol\":2}");
  CHECK(multi_quick_match() && ends("SIGN_IN_REQUIRED") && site_heard().empty());  // a guest: nobody is asked
  CHECK(sign_in("don"));
  site_heard();
  // This build has no stream: the way ends there. The address is kept until it is forgotten.
  CHECK(multi_quick_match() && ends("CONNECTION_LOST") && site_heard() == Heard{"GET " + ROOMS});
  CHECK(multi_join("12345") && ends("CONNECTION_LOST") && site_heard().empty());
  multi_forget();
  site_answers(404, "{}");
  CHECK(multi_quick_match() && ends("NOT_AVAILABLE") && site_heard() == Heard{"GET " + ROOMS});
  site_answers(200, "{\"url\":\"https://" + std::string(300, 'h') + "\"}");
  CHECK(multi_quick_match() && ends("CONNECTION_LOST"));

  // Given up while the site is silent; and the account changed, which gives it up as well once the site has answered.
  site_heard();
  site_holds = true;
  CHECK(multi_quick_match() && wait_until([] { return site_waiting == 1; }));
  multi_leave();
  CHECK(ends("") && site_waiting == 0);
  site_answers(200, "{\"url\":\"http://127.0.0.1:1\"}");
  CHECK(multi_quick_match() && wait_until([] { return site_waiting == 1; }));
  CHECK(sign_in("katsu"));
  site_heard();
  usleep(300000);
  site_holds = false;
  CHECK(ends("") && site_heard() == Heard{"GET " + ROOMS});

  // The game ends while the site is silent.
  site_holds = true;
  CHECK(multi_quick_match() && wait_until([] { return site_waiting == 1; }));
  const auto since = std::chrono::steady_clock::now();
  online_stop();
  CHECK(std::chrono::steady_clock::now() - since < std::chrono::milliseconds(1500) && site_waiting == 0 && multi_look()->status == MULTI_OUT);
  site_holds = false;
  CHECK(!multi_signed_in() && multi_quick_match() && ends("SIGN_IN_REQUIRED"));
  multi_forget();
  CHECK(online_start(dir.c_str(), "", "", "device secret"));
  online_stop();
  std::lock_guard<std::mutex> lock(site_mutex);
  CHECK(site_logged.find("multi: no room: NOT_AVAILABLE\n") != std::string::npos);
  CHECK(site_logged.find("12345") == std::string::npos && site_logged.find(DON) == std::string::npos && site_logged.find("127.0.0.1") == std::string::npos);
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  RoomServer none;
  CHECK(rooms_find(ROOMS, 2, cancel, &none) == "NOT_AVAILABLE");  // without the online side
  if (!online_start(argv[1], "", "", "device secret")) return 2;
  where();
  songs();
  whose();
  a_room(argv[1]);
  printf("site_rooms_test: %d checks, %d failed\n", checks, failures);
  return failures != 0;
}
