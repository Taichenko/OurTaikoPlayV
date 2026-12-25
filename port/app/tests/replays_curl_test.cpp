// The questions about recorded plays over net.cpp and libcurl themselves: connections that break, answers without an
// end, servers that say nothing. replays_curl_test.sh has the site for it.
//   replays_curl_test <empty folder> <certificate>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstring>

#include "../src/online_replays.h"

static int failures;
static double seconds(std::chrono::steady_clock::time_point from) { return std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count(); }

static void page(int which, const char* wanted, double least = 0, double most = 9) {
  const auto from = std::chrono::steady_clock::now();
  OnlineReplayAsk* ask = online_replay_ask_page(1, nullptr, which, 0);
  while (!online_replay_answered(ask) && seconds(from) < 30) usleep(1000);
  const double took = seconds(from);
  const char* const error = online_replay_error(ask);
  const OnlineReplayPage* got = online_replay_page(ask);
  const bool ok = online_replay_answered(ask) && !strcmp(error, wanted) && took >= least && took <= most && (got != nullptr) == !*wanted && (!got || got->count == 20);
  printf("page %2d: \"%s\" in %.2f s  %s\n", which, error, took, ok ? "ok" : "FAILED");
  failures += !ok;
  online_replay_forget(ask);
}

int main(int argc, char** argv) {
  if (argc < 3 || !online_start(argv[1], nullptr, argv[2], "secret")) return 2;
  auto from = std::chrono::steady_clock::now();
  while (!online_connected() && seconds(from) < 30) usleep(1000);
  if (!online_connected()) return printf("no lists\nFAILED\n"), 1;
  page(1, "");
  page(2, "");
  page(3, "NETWORK_ERROR");
  page(4, "NETWORK_ERROR");
  page(5, "RESPONSE_SIZE_LIMIT_EXCEEDED");
  page(6, "RESPONSE_SIZE_LIMIT_EXCEEDED");
  page(7, "NETWORK_TIMEOUT", 9.5, 12);
  page(8, "NETWORK_TIMEOUT", 9.5, 12);
  page(9, "NETWORK_ERROR");
  page(10, "HTTP_503");
  page(11, "HTTP_302");
  page(12, "API_JSON_INVALID");  // packed text cut short: libcurl lets that pass

  OnlineReplay listed = {};
  listed.server = 1;
  listed.course = 3;
  strcpy(listed.score_id, "made-up");
  memset(listed.song_id, '7', 32);
  from = std::chrono::steady_clock::now();
  OnlineReplayAsk* ask = online_replay_ask_record(&listed);
  while (!online_replay_answered(ask) && seconds(from) < 30) usleep(1000);
  Replay* record = online_replay_take_record(ask);
  printf("a record of %d presses in %.2f s, \"%s\"\n", record ? record->input_count : -1, seconds(from), online_replay_error(ask));
  failures += !record || record->input_count != ONLINE_MAX_INPUTS;
  replay_free(record);
  online_replay_forget(ask);

  // Given up while the server says nothing: the next one is not held up by it.
  ask = online_replay_ask_page(1, nullptr, 8, 0);
  usleep(500000);
  online_replay_forget(ask);
  page(1, "", 0, 3);

  // The site in trouble for four seconds each time, and as it was after them.
  const struct { int which; const char* error; } TROUBLES[] = {{20, "TLS_CERTIFICATE_VERIFY_FAILED"}, {21, "TLS_HANDSHAKE_FAILED"}, {22, "NETWORK_CONNECT_ERROR"}};
  for (const auto& trouble : TROUBLES) {
    page(trouble.which, "");
    usleep(200000);
    page(1, trouble.error);
    sleep(5);
    page(1, "");
  }

  // The game ends while the server says nothing.
  ask = online_replay_ask_page(1, nullptr, 8, 0);
  usleep(500000);
  from = std::chrono::steady_clock::now();
  online_stop();
  printf("ended in %.2f s, \"%s\"\n", seconds(from), online_replay_error(ask));
  failures += seconds(from) > 5 || strcmp(online_replay_error(ask), "DOWNLOAD_CANCELLED");
  online_replay_forget(ask);
  printf("%s\n", failures ? "FAILED" : "PASSED");
  return failures != 0;
}
