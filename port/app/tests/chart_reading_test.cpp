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

static void courses() {
  const auto as = [](const char* written, const char* plain) {
    same(written, song("1,", std::string("BPM:120\nCOURSE:") + written + "\nLEVEL:8\n"), song("1,", std::string("BPM:120\nCOURSE:") + plain + "\nLEVEL:8\n"));
  };
  as("Ura", "Edit");
  as("ura", "Edit");
  as("Edit_x", "Edit");
  as("Easy_2_3", "Easy");
  as("4", "Edit");
  as("1_x", "Normal");
  as("Oni_2", "Oni");
}

static void numbers() {
  same("BPM:90,5", song("1,", "BPM:90,5\nCOURSE:Oni\n"), song("1,", "BPM:90.5\nCOURSE:Oni\n"));
  same("BPM:180,", song("1,", "BPM:180, ,\nCOURSE:Oni\n"), song("1,", "BPM:180\nCOURSE:Oni\n"));
  same("OFFSET:-1,5", song("1,", "OFFSET:-1,5\nCOURSE:Oni\n"), song("1,", "OFFSET:-1.5\nCOURSE:Oni\n"));
  same("DEMOSTART:12,25", song("1,", "DEMOSTART:12,25\nCOURSE:Oni\n"), song("1,", "DEMOSTART:12.25\nCOURSE:Oni\n"));
  same("LEVEL:8,", song("1,", "COURSE:Oni\nLEVEL:8,\n"), song("1,", "COURSE:Oni\nLEVEL:8\n"));
  body("1,\n#BPMCHANGE 90,5\n1,\n1,", "1,\n#BPMCHANGE 90.5\n1,\n1,");
  body("1,\n#DELAY 0,5\n1,", "1,\n#DELAY 0.5\n1,");
  body("1,\n#DELAY 0.5,\n1,", "1,\n#DELAY 0.5\n1,");
  body("#MEASURE 3,/4\n1,\n1,", "#MEASURE 3/4\n1,\n1,");
  body("#MEASURE 3/4/8\n1,\n1,", "#MEASURE 3/4\n1,\n1,");
  body("#MEASURE 3,5/4,\n1,\n1,", "#MEASURE 3.5/4\n1,\n1,");
  body("#SUDDEN 2, 1,\n1,", "#SUDDEN 2 1\n1,");
  body("#SUDDEN 2,5 1,5\n1,", "#SUDDEN 2.5 1.5\n1,");
  body("#LANE_ALPHA 50, 200,\n1,", "#LANE_ALPHA 50 200\n1,");
  body("#LANE_ALPHA 12,5%\n1,", "#LANE_ALPHA 12.5%\n1,");
  body("#DELAY 0x10\n1,", "1,");  // no number
  // Upstream has no chart of these; they are played by what does read.
  same("BPM:90bpm", song("1,", "BPM:90bpm\nCOURSE:Oni\n"), song("1,", "BPM:90\nCOURSE:Oni\n"));
  body("#BPMCHANGE 90bpm\n1,\n1,", "#BPMCHANGE 90\n1,\n1,");
}

static void scrolls() {
  for (const char* none : {"abc", "0.8x", "", "0.8E", "1+1i*/", "0.75 + 0.5i", "1+", "+-1i"})
    body(std::string("#SCROLL 2\n1,\n#SCROLL ") + none + "\n1,", "#SCROLL 2\n1,\n1,");
  body("#SCROLL 1,5\n1,", "#SCROLL 1.5\n1,");
  body("#SCROLL 0.75 0.5i\n1,", "#SCROLL 0.75+0.5i\n1,");
  body("#SCROLL 1e-1+2i\n1,", "#SCROLL 0.1+2i\n1,");
  body("#SCROLL 1+2e+1i\n1,", "#SCROLL 1+20i\n1,");
  body("#SCROLL i i\n1,", "#SCROLL 0+1i\n1,");
  body("#SCROLL -i\n1,", "#SCROLL 0-1i\n1,");
  body("#SCROLL 1+i\n1,", "#SCROLL 1+1i\n1,");
  body("#SCROLL 2+0i\n1,", "#SCROLL 2\n1,");
  body("#SCROLL 1+2i+3\n1,", "#SCROLL 1+2i\n1,");
  body("#SCROLL inf\n1,", "#SCROLL Infinity\n1,");
  ++g_all;
  const ParseResult r = parse(song("#SCROLL -inf\n1,"));
  if (!(std::isinf(r.song.courses[0].notes[0].scroll) && r.song.courses[0].notes[0].scroll < 0 && r.song.courses[0].notes[0].scroll_y == 0)) ++g_bad, printf("FAIL #SCROLL -inf\n");
  for (const char* none : {"1 1 x", "x 1", "1 abc 1", "1", "", "1 1 1.5"}) body(std::string("#JPOSSCROLL ") + none + "\n1,", "1,");
  body("#JPOSSCROLL 0.5 100,5 1\n1,", "#JPOSSCROLL 0.5 100.5 1\n1,");
  body("#JPOSSCROLL 0,5 100+20i\n1,", "#JPOSSCROLL 0.5 100+20i 0\n1,");
}

static std::string crs(std::string text, const char* with) {
  for (std::size_t at = 0; (at = text.find('\n', at)) != std::string::npos; at += strlen(with)) text.replace(at, 1, with);
  return text;
}

static void blocks() {
  const std::string two = "BPM:120\nCOURSE:Easy\nLEVEL:2\n#START\n1,\n#END\nCOURSE:Oni\nLEVEL:8\n#START\n2,\n#END\n";
  same("lone CRs", crs(two, "\r"), two);
  same("CR LF", crs(two, "\r\n"), two);
  same("two byte order marks", "\xEF\xBB\xBF\xEF\xBB\xBFTITLE:Own\n" + two, "TITLE:Own\n" + two);
  same("no #END before COURSE:", "BPM:120\nCOURSE:Easy\nLEVEL:2\n#START\n1,\nCourse : Oni\nLEVEL:8\n#START\n2,\n#END\n", two);
  same("no #END at the end", "BPM:120\nCOURSE:Easy\nLEVEL:2\n#START\n1,\n#END\nCOURSE:Oni\nLEVEL:8\n#START\n2,", two);
  same("#START8", "BPM:120\nCOURSE:Oni\n#START8\n1,\n#END\n", "BPM:120\nCOURSE:Oni\n#START\n1,\n#END\n");
  same("#start", "BPM:120\nCOURSE:Oni\n#start p1\n1,\n#end\n", "BPM:120\nCOURSE:Oni\n#START P1\n1,\n#END\n");
  same("#STARTP1", "BPM:120\nCOURSE:Oni\n#STARTP1\n1,\n#END\n", "BPM:120\nCOURSE:Oni\n");
  body("1212,\u3000\n\u30001212,", "1212,\n1212,");
  body("12\u300012,\u00A0\u2003", "1212,");
  body("#SCROLL 2\u3000\n1,", "#SCROLL 2\n1,");
  body("7[\u30003]008,", "7[3]008,");
  body("12#12,", "1212,");
  same("wide spaces in headers", song("1,", "TITLE:\u3000Own\u3000\nBPM:150\u3000\nCOURSE:Easy\u3000\n"), song("1,", "TITLE:Own\nBPM:150\nCOURSE:Easy\n"));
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
  const auto both = [](const char* first, const char* second) {
    return "TITLE:Own\nCOURSE:" + std::string(first) + "\n#START\n1,\n#END\nCOURSE:" + second + "\n#START\n2,\n#END\n";
  };
  // What once was Oni's keeps those records.
  records("Ura alone", Found(dir, song("1,", "TITLE:Own\nCOURSE:Ura\n")).key(4), "Own|Oni");
  records("Edit alone", Found(dir, song("1,", "TITLE:Own\nCOURSE:Edit\n")).key(4), "Own|Edit");
  records("Oni before Ura", Found(dir, both("Oni", "Ura")).key(3), "Own|Oni");
  records("Ura after Oni", Found(dir, both("Oni", "Ura")).key(4), "Own|Edit");
  records("Ura before Oni", Found(dir, both("Ura", "Oni")).key(4), "Own|Oni");
  records("Oni after Ura", Found(dir, both("Ura", "Oni")).key(3), "Own|Edit");
  records("a title with a wide space", Found(dir, song("1,", "TITLE:Own\u3000\nCOURSE:Oni\n")).key(3), "Own\u3000|Oni");
  records("a file of lone CRs", Found(dir, crs(song("1,", "TITLE:Own\nCOURSE:Oni\n"), "\r")).key(3), "Own|Oni");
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
  courses();
  numbers();
  scrolls();
  blocks();
  names(dir + "/names");
  damaged();
  printf("%d of %d\n", g_all - g_bad, g_all);
  return g_bad != 0;
}
