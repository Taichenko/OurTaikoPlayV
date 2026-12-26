#include "remote_charts.h"

#include <pthread.h>

#include <atomic>
#include <cstdio>
#include <string>

#include "chart_digest.h"
#include "net.h"
#include "threads_vita.h"

namespace {

struct Work {
  pthread_t thread;
  bool begun = false;
  std::string path;
  double offset_sec = 0;
  int levels[2] = {};
  ChartDigestAsk asks[2];
  ChartDigest made[2];
  std::atomic<bool> done{false};
} work;

void* main_of(void*) {
  thread_be(PRIORITY_PICTURES, CORE_HELPERS);
  std::string tja;
  if (FILE* f = fopen(work.path.c_str(), "rb")) {
    char some[4096];
    for (size_t n; (n = fread(some, 1, sizeof some, f)) > 0;) tja.append(some, n);
    fclose(f);
  }
  for (int seat = 0; seat < 2; ++seat) {
    work.made[seat] = chart_digest(tja, work.asks[seat]);
    if (!work.made[seat].ok) net_log(("remote: the chart of " + std::string(seat ? "2P" : "1P") + " cannot be read: " + work.made[seat].refused).c_str());
  }
  work.done = true;
  return nullptr;
}

}  // namespace

extern "C" {

int remote_charts_begin(const char* tja_path, double offset_sec, const RemoteChart charts[2]) {
  remote_charts_drop();
  work.path = tja_path;
  work.offset_sec = offset_sec;
  for (int seat = 0; seat < 2; ++seat) {
    const RemoteSetup& setup = charts[seat].setup;
    ChartDigestAsk ask;
    ask.course = setup.course;
    ask.seat = seat;
    ask.together = true;
    ask.side = setup.side;
    ask.speed = setup.speed;
    ask.inverse = setup.inverse != 0;
    ask.display = setup.display != 0;
    ask.flipped.assign(charts[seat].flipped, charts[seat].flipped + charts[seat].flipped_count);
    ask.offset_sec = &work.offset_sec;
    work.levels[seat] = setup.level;
    ask.level = &work.levels[seat];
    work.asks[seat] = ask;
  }
  work.done = false;
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, 512 * 1024);
  work.begun = pthread_create(&work.thread, &attr, main_of, nullptr) == 0;
  pthread_attr_destroy(&attr);
  return work.begun;
}

int remote_charts_ready(char digests[2][REMOTE_HASH]) {
  if (!work.begun || !work.done) return 0;
  for (int seat = 0; seat < 2; ++seat) snprintf(digests[seat], REMOTE_HASH, "%s", work.made[seat].digest.c_str());
  return work.made[0].ok && work.made[1].ok ? 1 : -1;
}

void remote_charts_drop(void) {
  if (work.begun) pthread_join(work.thread, nullptr);
  work.begun = false;
  for (int seat = 0; seat < 2; ++seat) work.made[seat] = ChartDigest(), work.asks[seat] = ChartDigestAsk();
}

}  // extern "C"
