// マルチ演奏's room over a real connection: multi.cpp with everything it has on the console but the site, against the
// rooms of grpc_server.py on this machine. What happens in a room there is in its number.
//   multi_server_test <plain port> <TLS port> <ca.pem> <empty folder>     (port/scripts/test.sh does)
#include <openssl/pem.h>
#include <openssl/x509.h>

#include <chrono>
#include <cstring>

#include "../src/multi.h"
#include "../src/room_link.h"
#include "room_site.h"

static int checks, failures;
#define CHECK(c)                                                     \
  do {                                                               \
    ++checks;                                                        \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } \
  } while (0)

static const std::string ME(32, 'a');
static X509_STORE* store;
static bool status_is(int status, int ms = 9000) {
  return wait_until([=] { return multi_look()->status == status; }, ms);
}
static bool ends(const char* code) { return status_is(MULTI_OUT) && !strcmp(multi_look()->code, code); }
static bool next_event(MultiEvent* e) {
  return wait_until([=] { return multi_look(), multi_take(e) != 0; });
}
static void server_at(const std::string& url) {
  multi_forget();
  site_answers(200, "{\"url\":\"" + url + "\",\"protocol\":1,\"maxProtocol\":2,\"maxMembers\":5}");
}
static size_t logged(const char* line) {
  std::lock_guard<std::mutex> lock(site_mutex);
  size_t n = 0;
  for (size_t at = 0; (at = site_logged.find(line, at)) != std::string::npos; ++at) ++n;
  return n;
}

static void addresses() {
  char host[32];
  int port, tls;
  CHECK(room_address("https://net.ourtaiko.org", host, sizeof host, &port, &tls) && !strcmp(host, "net.ourtaiko.org") && port == 443 && tls);
  CHECK(room_address("https://h:8443/", host, sizeof host, &port, &tls) && !strcmp(host, "h") && port == 8443 && tls);
  CHECK(room_address("http://127.0.0.1:50051", host, sizeof host, &port, &tls) && port == 50051 && !tls && room_address("http://localhost", host, sizeof host, &port, &tls) && port == 80);
  for (const char* none : {"", "https://", "http://h.example", "http://127.0.0.1.example", "http://127.0.0.1@h", "https://u@h", "https://h/x", "https://h?x", "https://h:", "https://h:0",
                           "https://h:65536", "https://h:1x", "https://h:-1", "ftp://h", "h", "https://a b", "https://h\n", "https://\xE3\x81\x82", "https://0123456789012345678901234567890123"})
    CHECK(!room_address(none, host, sizeof host, &port, &tls));
}

static void refusals() {
  CHECK(multi_join("10001") && ends("ROOM_FULL") && !multi_look()->had_room);
  CHECK(multi_join("10002") && ends("ROOM_NOT_FOUND"));
  CHECK(multi_join("10003") && ends("ROOM_BUSY"));
  CHECK(multi_join("10004") && ends("UPDATE_REQUIRED"));
}

static void a_room() {
  MultiEvent e;
  CHECK(multi_quick_match() && status_is(MULTI_IN_ROOM));
  const MultiState* s = multi_look();
  CHECK(!strcmp(s->room.code, "48213") && s->room.is_public && s->me == ME && multi_is_host(s) && s->room.member_count == 1 && s->room.max_members == 5);
  CHECK(multi_send_stamp(0) && next_event(&e) && e.kind == MULTI_STAMP && e.stamp == 0 && e.who == ME);
  CHECK(multi_send_stamp(15) && next_event(&e) && e.stamp == 15);
  CHECK(multi_lock_members() && next_event(&e) && e.kind == MULTI_NOTICE && !strcmp(e.code, "NOT_HOST"));
  CHECK(multi_kick(ME.c_str()) && next_event(&e) && !strcmp(e.code, "NOT_IN_ROOM"));
  multi_leave();
  CHECK(ends("") && multi_look()->had_room);
  CHECK(multi_create_private() && status_is(MULTI_IN_ROOM) && !multi_look()->room.is_public);
  multi_stop();
  // kicked
  CHECK(multi_join("10013") && status_is(MULTI_IN_ROOM) && multi_returned() && ends("KICKED") && multi_look()->had_room && !multi_look()->has_room);
}

// ARefusedSessionIsTradedForOnce, by the server's own refusal
static void session() {
  trades_answer(200, "0");
  CHECK(sign_in("don"));
  trades_answer(200, "1");
  multi_forget();
  site_heard();
  CHECK(multi_create_private() && status_is(MULTI_IN_ROOM));
  const std::vector<std::string> heard = site_heard();
  CHECK(heard == (std::vector<std::string>{"GET " + ROOMS, "trade d"}));
  multi_stop();
  trades_answer(200, "2");  // and this one is refused as well
  CHECK(sign_in("don"));
  multi_forget();
  site_heard();
  CHECK(multi_create_private() && ends("AUTH_REQUIRED") && site_heard().size() == 2);
  trades_answer(200, "1");
  CHECK(sign_in("don"));
}

static void lost() {
  MultiEvent e;
  // twice in vain, then back
  CHECK(multi_join("10005") && status_is(MULTI_RECONNECTING) && multi_look()->has_room && !multi_look()->connected);
  const auto since = std::chrono::steady_clock::now();
  CHECK(status_is(MULTI_IN_ROOM) && next_event(&e) && !strcmp(e.code, "RECONNECTED"));
  const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - since).count();
  CHECK(took > 4.3 && took < 6);
  CHECK(logged("multi: attempt 2: CONNECTION_LOST") == 1 && !logged("attempt 3"));
  multi_leave();
  CHECK(ends(""));
  // the server starts anew
  CHECK(multi_join("10006") && status_is(MULTI_RECONNECTING) && status_is(MULTI_IN_ROOM) && !strcmp(multi_look()->room.code, "10006"));
  CHECK(next_event(&e) && !strcmp(e.code, "RECONNECTED"));
  multi_leave();
  CHECK(ends(""));
  // nobody there for five seconds, as when the console loses its Wi-Fi: upstream's three attempts are over by then
  CHECK(multi_join("10016") && status_is(MULTI_RECONNECTING) && status_is(MULTI_IN_ROOM) && !strcmp(multi_look()->room.code, "10016"));
  CHECK(next_event(&e) && !strcmp(e.code, "RECONNECTED") && logged("multi: attempt 3: CONNECTION_LOST") == 1);
  multi_leave();
  CHECK(ends(""));
  // the room did not outlive it
  CHECK(multi_join("10011") && status_is(MULTI_RECONNECTING) && ends("CONNECTION_LOST") && multi_look()->had_room);
  CHECK(logged("multi: attempt 1: ROOM_NOT_FOUND") == 1);
  // every attempt in vain, for as long as the server keeps the place; and left between two of them
  CHECK(multi_join("10014") && status_is(MULTI_RECONNECTING) && status_is(MULTI_OUT, 20000) && ends("CONNECTION_LOST") && multi_look()->had_room);
  CHECK(logged("multi: attempt 6: CONNECTION_LOST") == 1);
  CHECK(multi_join("10014") && status_is(MULTI_RECONNECTING));
  usleep(700000);
  multi_leave();
  CHECK(status_is(MULTI_OUT, 100) && !multi_look()->code[0] && multi_look()->had_room);
}

static void messages() {
  MultiEvent e;
  CHECK(multi_join("10007") && wait_until([] { return multi_look()->status_times == 2 && multi_left_ms(multi_look(), grpc_now()) > 0; }));
  const MultiState* s = multi_look();
  CHECK(s->started_round == 3 && s->room.member_count == 5 && s->room.phase == MULTI_PLAYING && s->room.round == 3 && s->rooms == 5);
  for (int i = 0; i < 5; ++i) CHECK(s->room.members[i].slot == i && s->room.members[i].playing && s->room.members[i].course == 3 && s->statuses[i].play.score == 1000 + i);
  const int64_t left = multi_left_ms(s, grpc_now());
  CHECK(left > 25000 && left <= 30000 && next_event(&e) && e.kind == MULTI_STAMP && e.stamp == 4 && !multi_take(&e));
  multi_stop();
  // a message over 1 MB, and one that is none: the stream is given up, the room found again
  for (const char* number : {"10008", "10009"}) {
    CHECK(multi_join(number) && status_is(MULTI_RECONNECTING) && status_is(MULTI_IN_ROOM) && next_event(&e) && !strcmp(e.code, "RECONNECTED"));
    CHECK(!strcmp(multi_look()->room.code, number) && multi_look()->room.phase == MULTI_LOBBY);
    multi_leave();
    CHECK(ends(""));
  }
  // 900 KB of a chart that is none
  const char* code;
  CHECK(multi_join("10012") && wait_until([] { return multi_look()->room.has_song != 0; }));
  CHECK(multi_look()->described && !multi_song(multi_look(), nullptr, 0, &code) && !strcmp(code, "CHART_NOT_FOUND") && multi_look()->connected);
  multi_stop();
}

static void in_the_middle() {
  // The server does not answer the join.
  CHECK(multi_join("10010") && wait_until([] { return multi_look()->connected != 0; }));
  usleep(100000);
  CHECK(multi_look()->status == MULTI_JOINING);
  auto since = std::chrono::steady_clock::now();
  const auto took = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - since).count(); };
  multi_leave();
  CHECK(ends("") && !multi_look()->had_room && took() < 0.5);
  CHECK(multi_join("10010") && wait_until([] { return multi_look()->connected != 0; }));
  since = std::chrono::steady_clock::now();
  multi_stop();
  CHECK(took() < 0.5);
  // At any moment of the way in, and in the room.
  for (int i = 0; i < 40; ++i) {
    CHECK(multi_create_private());
    usleep((useconds_t)i * 1500);
    if (i & 1) multi_leave();
    else multi_stop();
    CHECK(status_is(MULTI_OUT));
  }
  // Signed out in the room.
  CHECK(multi_create_private() && status_is(MULTI_IN_ROOM));
  online_use_guest();
  CHECK(ends("") && multi_look()->had_room && multi_create_private() && ends("SIGN_IN_REQUIRED"));
  // Nobody is there; and the server's TLS is none of ours.
  CHECK(sign_in("don"));
  server_at("http://127.0.0.1:1");
  CHECK(multi_create_private() && ends("CONNECTION_LOST") && !multi_look()->had_room);
  server_at("http://room.example");
  CHECK(multi_create_private() && ends("CONNECTION_LOST"));
}

int main(int argc, char** argv) {
  if (argc < 5) return 2;
  setvbuf(stdout, nullptr, _IOLBF, BUFSIZ);
  store = X509_STORE_new();
  FILE* f = fopen(argv[3], "r");
  X509* ca = f ? PEM_read_X509(f, nullptr, nullptr, nullptr) : nullptr;
  if (!ca || !X509_STORE_add_cert(store, ca) || !online_start(argv[4], "", "", "device secret")) return 2;
  fclose(f);
  addresses();
  trades_answer(200, "1");
  CHECK(sign_in("don"));
  server_at(std::string("https://localhost:") + argv[2]);
  CHECK(multi_create_private() && ends("CONNECTION_LOST"));  // nothing to check its certificate by
  room_certificates = [] { return store; };
  a_room();
  refusals();
  server_at(std::string("http://127.0.0.1:") + argv[1]);
  a_room();
  session();
  lost();
  messages();
  in_the_middle();
  // The game ends in a room: it is told, and nothing is left.
  server_at(std::string("https://localhost:") + argv[2]);
  CHECK(multi_create_private() && status_is(MULTI_IN_ROOM));
  online_stop();
  CHECK(multi_look()->status == MULTI_OUT && !multi_look()->has_room);
  X509_free(ca);
  X509_STORE_free(store);
  for (const char* secret : {"48213", "10001", "P0", "localhost"}) CHECK(!logged(secret));
  printf("multi_server_test: %d checks, %d failed\n", checks, failures);
  return failures != 0;
}
