// A course's blocks for one player, 1P and 2P: which is played alone, which a side asked for gives, and that asking
// changes neither what is played alone nor the song list. Each must be, to the byte, what the same block is by itself
// in a file.
//   chart_sides_test <empty folder>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

#include "songlib.h"
#include "tja.hpp"

static int g_bad, g_all;
static std::string g_dir;

static void check(const std::string& what, bool good) {
  ++g_all;
  if (!good) ++g_bad, printf("FAIL %s\n", what.c_str());
}

// What the song list finds in a folder with this one chart.
struct Found {
  OtpvSongEntry songs[16];
  int count = 0;
  explicit Found(const std::string& tja, const char* folder = "/file") {
    const std::string dir = g_dir + folder;
    std::filesystem::create_directories(dir);
    std::ofstream(dir + "/a.tja", std::ios::binary) << tja;
    OtpvFolder folders[OTPV_MAX_FOLDERS];
    int n;
    songlib_keep_scan(nullptr);
    count = songlib_scan(dir.c_str(), songs, 16, folders, &n);
  }
  ~Found() { songlib_free_search(songs, count); }
  const OtpvSongEntry* song() const {
    for (int i = 0; i < count; ++i)
      if (songs[i].tja_path[0]) return &songs[i];
    return nullptr;
  }
};

// Every byte of a chart as it is played, "" for none. `side` -1: as for one player.
static std::string bytes(const OtpvSongEntry* song, int course, int side) {
  int slot = 0;
  while (song && slot < song->num_courses && song->courses[slot].course_id != course) ++slot;
  OtpvLoadedChart c;
  if (!song || !(side < 0 ? songlib_load_chart(song, slot, &c) : songlib_load_side(song, slot, side, &c))) return "";
  std::string out;
  const auto add = [&](const auto* list, int count) { out += std::to_string(count) + ":" + std::string((const char*)list, sizeof *list * (size_t)count); };
  add(c.notes, c.note_count);
  add(c.bars, c.bar_count);
  add(c.gogos, c.gogo_count);
  add(c.judge_moves, c.judge_move_count);
  add(c.tempos, c.tempo_count);
  add(c.clocks, c.clock_count);
  add(c.lane_alphas, c.lane_alpha_count);
  add(c.branches, c.branch_count);
  add(c.events, c.event_count);
  const double about[] = {c.bpm, c.offset_ms, c.duration_ms, c.level, (double)c.course_id, (double)c.total_hittable, (double)c.balloon_total, (double)c.has_branch};
  add(about, 8);
  songlib_free_chart(&c);
  return out;
}

static const std::string HEAD = "TITLE:Sides\nBPM:150\nOFFSET:-1.25\nCOURSE:Oni\nLEVEL:8\nBALLOON:5,7\n";
static const std::string SINGLE = "\n1111,\n7008,\n#END\n", FIRST = " P1\n1020,\n7008,\n7008,\n#END\n", SECOND = " P2\n2,\n#SCROLL 2\n#BPMCHANGE 200\n70080003,\n#GOGOSTART\n4,\n#END\n";

static void plays(const char* what, const std::string& tja, const std::string& alone, const std::string& single, const std::string& p1, const std::string& p2) {
  const Found file(tja);
  const std::string* const want[] = {&alone, &single, &p1, &p2};
  static const char* const NAMES[] = {"alone", "single", "p1", "p2"};
  for (int side = -1; side < 3; ++side) {
    const std::string& block = *want[side + 1];
    const std::string got = bytes(file.song(), 3, side);
    check(std::string(what) + ", " + NAMES[side + 1], block.empty() ? got.empty() : !got.empty() && got == bytes(Found(block, "/block").song(), 3, -1));
  }
  check(std::string(what) + ", no such side", bytes(file.song(), 3, 3).empty());
}

static void blocks() {
  const std::string s = HEAD + "#START" + SINGLE, a = HEAD + "#START" + FIRST, b = HEAD + "#START" + SECOND;
  const auto of = [](std::initializer_list<const std::string*> starts) {
    std::string out = HEAD;
    for (const std::string* one : starts) out += "#START" + *one;
    return out;
  };
  plays("single alone", s, s, s, "", "");
  plays("P1 alone", a, a, "", a, "");
  plays("P2 alone", b, b, "", "", b);  // upstream does not list it for 1P; the port always has
  plays("P1, P2", of({&FIRST, &SECOND}), a, "", a, b);
  plays("P2, P1", of({&SECOND, &FIRST}), a, "", a, b);
  plays("single, P2", of({&SINGLE, &SECOND}), s, s, "", b);
  plays("single, P1, P2", of({&SINGLE, &FIRST, &SECOND}), s, s, a, b);
  plays("P1, P2, single", of({&FIRST, &SECOND, &SINGLE}), s, s, a, b);
  plays("P2, P1, single", of({&SECOND, &FIRST, &SINGLE}), s, s, a, b);

  // A side written twice, which upstream takes no song for: the first counts.
  const std::string other = " P2\n3333,\n#END\n", plain = "\n4444,\n#END\n";
  plays("P2 twice", of({&FIRST, &SECOND, &other}), a, "", a, b);
  plays("P2 twice alone", of({&SECOND, &other}), b, "", "", b);
  plays("single twice", of({&SINGLE, &SECOND, &plain}), s, s, "", b);

  // Without #END a block lasts to the next COURSE: or to the end of the file; a #START in it begins the next.
  const std::string open = FIRST.substr(0, FIRST.size() - 5), open2 = SECOND.substr(0, SECOND.size() - 5);
  plays("no #END before COURSE:", HEAD + "#START" + open + b.substr(b.find("COURSE:")), a, "", a, b);
  plays("no #END before COURSE:, P2", HEAD + "#START" + open2 + a.substr(a.find("COURSE:")), a, "", a, b);

  // Each block's own headers.
  const std::string nine = "COURSE:Oni\nLEVEL:9\nBALLOON:30\n#BMSCROLL\n#START";
  const std::string top = "TITLE:Sides\nBPM:150\nOFFSET:-1.25\n";
  plays("a COURSE: each", s + nine + FIRST + nine + SECOND, s, s, top + nine + FIRST, top + nine + SECOND);

  // Branches, each side's own.
  const auto branching = [](const char* player, const char* expert) {
    return std::string(player) + "\n1111,\n#BRANCHSTART p,50,80\n#N\n1,\n#E\n" + expert + ",\n#M\n#LEVELHOLD\n3000500000000008,\n#BRANCHEND\n#SECTION\n22,\n#END\n";
  };
  const std::string bs = branching("", "22"), b1 = branching(" P1", "2222"), b2 = branching(" P2", "7008");
  plays("branches", of({&b2, &b1, &bs}), HEAD + "#START" + bs, HEAD + "#START" + bs, HEAD + "#START" + b1, HEAD + "#START" + b2);
  plays("branches of two", of({&b2, &b1}), HEAD + "#START" + b1, "", HEAD + "#START" + b1, HEAD + "#START" + b2);
  plays("branches on one side", of({&SINGLE, &b2}), s, s, "", HEAD + "#START" + b2);
}

// The list, the records and what is shown of a course are those of the block played alone.
static void list() {
  const std::string text = HEAD + "#START" + SECOND + "#START" + FIRST + "COURSE:Hard\nLEVEL:5\n#START" + SECOND + "COURSE:Easy\nLEVEL:2\n#START" + SECOND + "#START" + SINGLE;
  const Found file(text);
  const OtpvSongEntry* s = file.song();
  check("three courses", s && s->num_courses == 3 && s->courses[0].course_id == 0 && s->courses[1].course_id == 2 && s->courses[2].course_id == 3);
  if (!s) return;
  check("their notes", s->courses[0].total_hittable == 4 && s->courses[1].total_hittable == 3 && s->courses[2].total_hittable == 2);
  check("their records", s->courses[2].score_key == songlib_hash("Sides|Oni") && s->courses[1].score_key == songlib_hash("Sides|Hard") && s->courses[0].score_key == songlib_hash("Sides|Easy"));
  check("a course that is not there", bytes(s, 4, 2).empty());
  check("a course without that side", bytes(s, 2, 1).empty() && bytes(s, 2, 0).empty() && !bytes(s, 2, 2).empty());
  OtpvSongEntry built = file.songs[file.count - 1];
  check("a built-in song", built.builtin_idx >= 0 && !bytes(&built, built.courses[0].course_id, 0).empty() && bytes(&built, built.courses[0].course_id, 1).empty());
}

// ChartSideTests.OnlineAndLocalShareTheReadOrder, for each set of blocks a course may have.
static void seats() {
  static const int WANT[2][2][8] = {{{-1, 0, 1, 0, -1, 0, 1, 0}, {-1, 0, 1, 0, 2, 0, 2, 0}}, {{-1, 0, 1, 1, -1, 0, 1, 1}, {-1, 0, 1, 0, 2, 2, 2, 2}}};
  for (int together = 0; together < 2; ++together)
    for (int seat = 0; seat < 2; ++seat)
      for (unsigned sides = 0; sides < 8; ++sides)
        check("seat " + std::to_string(seat) + " of blocks " + std::to_string(sides), ot::tja::seat_side(sides, seat, together != 0) == WANT[together][seat][sides]);
}

int main(int argc, char** argv) {
  g_dir = argc > 1 ? argv[1] : ".";
  blocks();
  list();
  seats();
  printf("%d of %d\n", g_all - g_bad, g_all);
  return g_bad != 0;
}
