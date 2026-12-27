// songlib_scan with songlib_keep_scan: what it remembers of the charts gives the same songs as reading them,
// also after some have changed, gone or come, and with a file that is cut short.
//   c++ -std=c++17 -Iport/src/tja -Iport/app/src port/app/tests/scan_test.cpp port/app/src/songlib.cpp
//       port/app/src/charset.cpp port/app/src/lang.c port/src/tja/tja.cpp -o scan_test
//   scan_test <empty folder>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "lang.h"
#include "songlib.h"

namespace fs = std::filesystem;
static int g_bad;
#define CHECK(x) (void)((x) || (++g_bad, printf("line %d: %s\n", __LINE__, #x)))

struct Songs : std::vector<OtpvSongEntry> {
  using std::vector<OtpvSongEntry>::vector;
  Songs(Songs&&) = default;
  ~Songs() { songlib_free_search(data(), (int)size()); }
};

static OtpvFolder folders[OTPV_MAX_FOLDERS];
static Songs scan(const std::string& dir, const char* kept) {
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

// SongDisplay, LocalSongScanner.ReadBoxDef: a chart's and a folder's names in each language, from the scan and from
// what is kept of it, and changed where they are.
static void languages(const std::string& root) {
  const std::string dir = root + "/named", kept = root + "/named.cache", tail = "\nBPM:150\nCOURSE:Oni\nLEVEL:8\n#START\n1020,\n#END\n";
  for (const char* folder : {"/A", "/B", "/C", "/D"}) fs::create_directories(dir + folder);
  std::ofstream(dir + "/A/box.def") << "#TITLE:Own\n#TITLEEN:English\n#TITLEJA:日本\n#TITLEZH:中文\n#GENRE:Anime\n";
  std::ofstream(dir + "/B/box.def") << "#TITLE:Own\n#TITLEJA:日本\n#GENRE:Anime\n";
  std::ofstream(dir + "/C/box.def") << "#TITLE:Own\n#TITLEZHHANS:旧名\n#GENRE:Anime\n";  // what this read before there were languages
  std::ofstream(dir + "/D/box.def") << "#GENRE:Anime\n";
  std::ofstream(dir + "/A/all.tja") << "TITLE:Own\nTITLEEN:English\nTITLEJA:日本\nTITLEZH:中文\nSUBTITLE:--Sub\nSUBTITLEEN:--By E\nSUBTITLEJA:J" << tail;
  std::ofstream(dir + "/B/some.tja") << "TITLE:Own\nTITLEEN: \nTITLECN:中文\nSUBTITLE:++Sub" << tail;
  std::ofstream(dir + "/C/plain.tja") << "TITLE:Own" << tail;
  std::ofstream(dir + "/D/plain.tja") << "TITLE:Own" << tail;
  struct Want { Lang lang; const char *folders[4], *all[2], *some[2]; };
  const Want WANT[] = {{LANG_EN, {"English", "Own", "Own", "D"}, {"English", "By E"}, {"Own", "Sub"}},
                       {LANG_JA, {"日本", "日本", "Own", "D"}, {"日本", "J"}, {"Own", "Sub"}},
                       {LANG_ZH, {"中文", "Own", "旧名", "D"}, {"中文", "Sub"}, {"中文", "Sub"}}};
  const char* const LOCAL[LANGUAGES] = {"Local", "ローカル", "本地谱面"};
  auto of = [](const Songs& songs, const char* name) -> const OtpvSongEntry* {
    for (const OtpvSongEntry& s : songs)
      if (s.folder > 0 && strstr(s.tja_path, name)) return &s;
    return nullptr;
  };
  auto shown = [](const char* subtitle) { return !strncmp(subtitle, "--", 2) || !strncmp(subtitle, "++", 2) ? subtitle + 2 : subtitle; };
  auto right = [&](const Songs& songs, const Want& want) {
    const OtpvSongEntry *all = of(songs, "all.tja"), *some = of(songs, "some.tja");
    if (!all || !some) return false;
    bool good = !strcmp(folders[0].title, LOCAL[want.lang]) && !strcmp(all->title, want.all[0]) && !strcmp(shown(all->subtitle), want.all[1]) &&
                !strcmp(some->title, want.some[0]) && !strcmp(shown(some->subtitle), want.some[1]);
    for (int f = 1; f < 5; ++f) {
      bool found = false;
      for (const char* one : want.folders) found |= !strcmp(folders[f].title, one);
      good &= found;
    }
    good &= !strcmp(folders[all->folder].title, want.folders[0]) && !strcmp(folders[some->folder].title, want.folders[1]);
    if (!good) printf("  language %d: %s, %s / %s, %s / %s in %s and %s\n", (int)want.lang, folders[0].title, all->title, all->subtitle, some->title, some->subtitle,
                      folders[all->folder].title, folders[some->folder].title);
    return good;
  };
  for (const Want& want : WANT) {  // the first writes what is kept, the others read it
    lang_set(want.lang);
    CHECK(right(scan(dir, nullptr), want));
    CHECK(right(scan(dir, kept.c_str()), want));
  }
  const Songs songs = scan(dir, kept.c_str());
  int count = 0;
  while (count < OTPV_MAX_FOLDERS && folders[count].title[0]) ++count;
  for (int turn = 0; turn < 2; ++turn)
    for (const Want& want : WANT) {
      lang_set(want.lang);
      songlib_name_songs(const_cast<OtpvSongEntry*>(songs.data()), (int)songs.size());
      songlib_name_folders(folders, count);
      CHECK(right(songs, want));
      char title[96], subtitle[96];
      songlib_own_names(of(songs, "all.tja"), title, subtitle);
      CHECK(!strcmp(title, "Own") && !strcmp(shown(subtitle), "Sub"));
      // the records are the chart's, whatever it is called
      CHECK(of(songs, "all.tja")->courses[0].score_key == of(scan(dir, nullptr), "all.tja")->courses[0].score_key);
    }
  lang_set(LANG_ZH);
}

// ABoxDefNamesItsFoldersBackdrop: the last #SCENEPRESET of a box.def is the one.
static void presets(const std::string& root) {
  const std::string dir = root + "/preset";
  fs::create_directories(dir + "/Outer/Quiet/Inner");
  std::ofstream(dir + "/Outer/box.def") << "#TITLE:Outer\n#SCENEPRESET: TOHO \n";
  std::ofstream(dir + "/Outer/Quiet/box.def") << "#TITLE:Quiet\n";
  std::ofstream(dir + "/Outer/Quiet/Inner/box.def") << "#TITLE:Inner\n#SCENEPRESET:MIKU\n#SCENEPRESET:GUMI\n";
  chart(dir + "/Outer/o.tja", "O", "");
  chart(dir + "/Outer/Quiet/q.tja", "Q", "");
  chart(dir + "/Outer/Quiet/Inner/i.tja", "I", "");
  const Songs songs = scan(dir, nullptr);
  CHECK(songs.size() >= 3);  // and the built-in ones
  const auto preset = [&](const char* title) -> std::string {
    for (const OtpvSongEntry& s : songs) if (!strcmp(s.title, title)) return folders[s.folder].preset;
    return "?";
  };
  CHECK(preset("O") == "TOHO" && preset("Q").empty() && preset("I") == "GUMI");
  std::ofstream(dir + "/Outer/o.tja", std::ios::app) << "SCENEPRESET:IMAS\n";
  OtpvLoadedChart loaded;
  for (const OtpvSongEntry& s : songs) {
    CHECK(songlib_load_chart(&s, 0, &loaded) != 0);
    CHECK(!strcmp(loaded.preset, strcmp(s.title, "O") ? "" : "IMAS"));
    songlib_free_chart(&loaded);
  }
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  presets(argv[1]);
  languages(argv[1]);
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
