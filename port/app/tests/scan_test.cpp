// songlib_scan with songlib_keep_scan: what it remembers of the charts gives the same songs as reading them,
// also after some have changed, gone or come, and with a file that is cut short.
//   c++ -std=c++17 -Iport/src/tja -Iport/app/src port/app/tests/scan_test.cpp port/app/src/songlib.cpp
//       port/app/src/charset.cpp port/src/tja/tja.cpp -o scan_test
//   scan_test <empty folder>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "songlib.h"

namespace fs = std::filesystem;
static int g_bad;
#define CHECK(x) (void)((x) || (++g_bad, printf("line %d: %s\n", __LINE__, #x)))

struct Songs : std::vector<OtpvSongEntry> {
  using std::vector<OtpvSongEntry>::vector;
  Songs(Songs&&) = default;
  ~Songs() { songlib_free_search(data(), (int)size()); }
};

static Songs scan(const std::string& dir, const char* kept) {
  static OtpvFolder folders[OTPV_MAX_FOLDERS];
  Songs songs(OTPV_MAX_LOCAL_SONGS);
  int n = 0;
  songlib_keep_scan(kept);
  songs.resize((size_t)songlib_scan(dir.c_str(), songs.data(), (int)songs.size(), folders, &n));
  return songs;
}

static bool same(const Songs& a, const Songs& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    OtpvSongEntry x = a[i], y = b[i];
    if (strcmp(x.search ? x.search : "", y.search ? y.search : "")) return false;
    x.search = y.search = nullptr;
    if (memcmp(&x, &y, sizeof x)) return false;
  }
  return true;
}

static void chart(const std::string& path, const std::string& title, const std::string& wave) {
  std::ofstream(path) << "TITLE:" << title << "\nMAKER:somebody\nBPM:150\nWAVE:" << wave
                      << "\nCOURSE:Oni\nLEVEL:8\n#START\n1020,\n1122,\n#END\nCOURSE:Easy\nLEVEL:2\n#START\n1000,\n#END\n";
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  const std::string dir = std::string(argv[1]) + "/songs", kept = std::string(argv[1]) + "/songs.cache";
  fs::create_directories(dir + "/A");
  std::ofstream(dir + "/A/box.def") << "#TITLE:A\n#GENRE:Anime\n";
  for (int i = 0; i < 20; ++i) {
    const std::string name = dir + "/A/" + std::to_string(i);
    chart(name + ".tja", "Song " + std::to_string(i), std::to_string(i) + ".ogg");
    if (i % 5) std::ofstream(name + ".ogg") << "x";
  }
  const auto plain = scan(dir, nullptr);
  CHECK(plain.size() >= 20);
  CHECK(same(plain, scan(dir, kept.c_str())));
  CHECK(fs::exists(kept));
  CHECK(same(plain, scan(dir, kept.c_str())));
  // It is read, not only written: an entry in it that differs shows.
  {
    std::fstream f(kept, std::ios::in | std::ios::out | std::ios::binary);
    std::string all((std::istreambuf_iterator<char>(f)), {});
    const size_t at = all.find("Song 7");
    CHECK(at != std::string::npos);
    f.clear();
    f.seekp((std::streamoff)at);
    f << "Sung";
  }
  CHECK(!same(plain, scan(dir, kept.c_str())));
  chart(dir + "/A/7.tja", "Another title", "7.ogg");
  chart(dir + "/A/new.tja", "New", "1.ogg");
  std::ofstream(dir + "/A/5.ogg") << "x";  // music that was missing
  fs::remove(dir + "/A/6.ogg");
  fs::remove(dir + "/A/8.tja");
  const auto changed = scan(dir, nullptr);
  CHECK(changed.size() == plain.size());
  CHECK(!same(plain, changed));
  CHECK(same(changed, scan(dir, kept.c_str())));
  for (const uintmax_t left : {(uintmax_t)0, (uintmax_t)6, (uintmax_t)40, fs::file_size(kept) / 2}) {
    fs::resize_file(kept, left);
    CHECK(same(changed, scan(dir, kept.c_str())));
  }
  printf("scan_test: %d failed\n", g_bad);
  return g_bad != 0;
}
