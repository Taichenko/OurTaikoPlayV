// The ways of writing a chart that the port once read unlike upstream (TJAParser v0.24.0): each must read as the plain
// chart it means. Also what a damaged file may do, and that the records of a chart are found again.
//   chart_reading_test <empty folder>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "songlib.h"
#include "tja.hpp"

using namespace ot::tja;

static int g_bad, g_all;

// Everything a chart has that is played or shown, as text.
static std::string dump(const std::string& tja) {
  const ParseResult r = parse(tja);
  std::string out;
  char line[512];
  const auto add = [&](const char* what, std::initializer_list<double> numbers) {
    out += what;
    for (double v : numbers) snprintf(line, sizeof line, " %.12g", v), out += line;
    out += '\n';
  };
  add("song", {r.song.bpm, r.song.offset_sec, r.song.demo_start_sec});
  out += r.song.title + "|" + r.song.subtitle + "|" + r.song.wave + "\n";
  for (const CourseChart& c : r.song.courses) {
    add(course_name(c.course), {c.level, (double)c.side, c.bpm, c.duration_ms, (double)c.measures, (double)c.balloon_total});
    for (const Note& n : c.notes)
      add("n", {(double)n.kind, n.time_ms, n.end_ms, n.bpm, n.scroll, n.scroll_y, (double)n.scroll_mode, n.sudden_show, n.sudden_move, (double)n.balloon_hits, (double)n.route});
    for (const BarLine& b : c.bars) add("b", {b.time_ms, b.bpm, b.scroll, b.scroll_y, (double)b.visible});
    for (const Tempo& t : c.tempos) add("t", {t.time_ms, t.resume_ms, t.bpm});
    for (const LaneAlpha& a : c.lane_alphas) add("a", {a.start_ms, a.end_ms, a.alpha});
    for (const JudgeMove& j : c.judge_moves) add("j", {j.time_ms, j.duration_ms, j.move_x, j.move_y});
  }
  return out;
}

static void same(const char* what, const std::string& written, const std::string& plain) {
  ++g_all;
  const std::string a = dump(written), b = dump(plain);
  if (a == b) return;
  ++g_bad;
  std::size_t from = 0;
  for (std::size_t i = 0; i < a.size() && i < b.size() && a[i] == b[i]; ++i)
    if (a[i] == '\n') from = i + 1;
  printf("FAIL %s: %s, not %s\n", what, a.substr(from, a.find('\n', from) - from).c_str(), b.substr(from, b.find('\n', from) - from).c_str());
}

static std::string song(const std::string& body, const std::string& headers = "BPM:120\nCOURSE:Oni\nLEVEL:8\n") {
  return headers + "#START\n" + body + "\n#END\n";
}
static void body(const std::string& written, const std::string& plain) { same(written.c_str(), song(written), song(plain)); }

static void comments() {
  body("12/* 11 */12,", "1212,");
  body("12/* 11\n22, */\n12,", "1212,");
  body("/**/1212,/* a *//* b */", "1212,");
  body("#SCROLL/* x */2\n1,", "#SCROLL 2\n1,");  // a space is left
  body("#SCROLL 2/* x */5\n1,", "#SCROLL 2 5\n1,");
  body("12// 11 /* \n12,", "1212,");
  body("12/* // */12,", "1212,");
  body("12/* a /* b */12,", "1212,");  // they do not nest
  body("12*/12,", "12*/12,");
  same("a block in a comment", song("1212,") + "/*\n" + song("2222,", "COURSE:Edit\n") + "*/\n", song("1212,"));
  same("one that is not closed", song("1212,") + "/*\n" + song("2222,", "COURSE:Edit\n"), song("1212,"));
  same("in a header", song("1212,", "TITLE:Two /* 2 */ words\nBPM:/* fast */180\nCOURSE:Oni\n"), song("1212,", "TITLE:Two   words\nBPM:180\nCOURSE:Oni\n"));
  // As Black Widow has it, before a branch.
  body("1011,\n/* 此处的分歧点，\n * 故隐去 #N\n*/\n#BRANCHSTART p,-5,72.5\n#E\n3011,\n#M\n1111,\n#BRANCHEND\n1,",
       "1011,\n#BRANCHSTART p,-5,72.5\n#E\n3011,\n#M\n1111,\n#BRANCHEND\n1,");
}

// What the song list finds in a folder with this one chart.
struct Found {
  OtpvSongEntry songs[16];
  int count = 0;
  Found(const std::string& dir, const std::string& tja) {
    std::filesystem::create_directories(dir);
    std::ofstream(dir + "/a.tja", std::ios::binary) << tja;
    OtpvFolder folders[OTPV_MAX_FOLDERS];
    int n;
    songlib_keep_scan(nullptr);
    count = songlib_scan(dir.c_str(), songs, 16, folders, &n);
  }
  ~Found() { songlib_free_search(songs, count); }
  uint64_t key(int course) const {
    for (int i = 0; i < count; ++i)
      for (int c = 0; songs[i].tja_path[0] && c < songs[i].num_courses; ++c)
        if (songs[i].courses[c].course_id == course) return songs[i].courses[c].score_key;
    return 0;
  }
};

static void records(const char* what, uint64_t got, const char* key) {
  ++g_all;
  if (got == songlib_hash(key)) return;
  ++g_bad;
  printf("FAIL the records of %s are not under %s\n", what, key);
}

static void names(const std::string& dir) {
  const Found f(dir, "/* TITLEEN:No */\nTITLE:Own /* 1 */\nTITLEEN:Eng/* 2 */lish\nTITLEJA:日本 // 3\nMAKER:some/*\n*/\nBPM:150\nCOURSE:Oni\nLEVEL:8\n#START\n1,\n#END\n");
  ++g_all;
  if (!f.songs[0].search || strcmp(f.songs[0].search, "Own\nEng lish\n日本\nsome")) ++g_bad, printf("FAIL names: %s\n", f.songs[0].search ? f.songs[0].search : "none");
  records("a title with a comment", f.key(3), "Own /* 1 */|Oni");
  records("a title", Found(dir, song("1,", "TITLE: Own //x\nCOURSE:Oni\n")).key(3), "Own|Oni");
  records("no title", Found(dir, song("1,", "COURSE:Oni\n")).key(3), "Untitled|Oni");
  const std::string longer(200, 'x');
  records("a long title", Found(dir, song("1,", "TITLE:" + longer + "\nCOURSE:Oni\n")).key(3), (longer.substr(0, 95) + "|Oni").c_str());
}

static void damaged() {
  for (const std::string& text : std::vector<std::string>{
           "", "/", "/*", "/*/", "*/", "/* /* */ */", "#START", "#START\n/*", "COURSE:", ":", "\n", "\r", "\xEF\xBB\xBF", "\xEF\xBB", "\xE3\x80", song("1\xE3"),
           song(std::string(3000000, '1')), song(std::string(1000000, '/')), "/*" + std::string(3000000, '*'), song("1," + std::string(1000000, ' ') + "\n1,"),
           song("7[" + std::string(1000000, '9') + "]08,"), std::string(1000000, '\n'), song("#SCROLL " + std::string(100000, '9') + "i\n1,"),
           song("#JPOSSCROLL\n#JPOSSCROLL ,\n#SUDDEN ,\n#SCROLL ,\n#DELAY ,\n#LANE_ALPHA %\n1,"), song("#SCROLL +\n#SCROLL -i-i\n#SCROLL i i\n#SCROLL e\n1,")}) {
    ++g_all;
    dump(text);
  }
}

int main(int argc, char** argv) {
  const std::string dir = argc > 1 ? argv[1] : ".";
  comments();
  names(dir + "/names");
  damaged();
  printf("%d of %d\n", g_all - g_bad, g_all);
  return g_bad != 0;
}
