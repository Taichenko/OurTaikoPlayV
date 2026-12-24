// 段位道場's courses, exams, records and menus (dan.cpp), by what upstream's own tests expect of them
// (DanTests, DanResultLogicTests, DanSelectLogicTests, DanSelectPagesTests).
//   dan_test <empty folder> [a server's answer to /game/dans]
#include <sys/stat.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../src/dan.h"
#include "../src/lang.h"
#include "../src/net.h"

static int checks, failures;
#define CHECK(c)                                                     \
  do {                                                               \
    ++checks;                                                        \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } \
  } while (0)

static std::string root;
static std::vector<OtpvSongEntry> songs;

static void write(const std::string& path, const std::string& text) {
  FILE* f = fopen(path.c_str(), "wb");
  fwrite(text.data(), 1, text.size(), f);
  fclose(f);
}
static std::string sha256(const std::string& text) {
  NetHash hash;
  hash.add(text.data(), text.size());
  std::string out;
  for (unsigned char b : hash.digest()) { char two[3]; snprintf(two, sizeof two, "%02x", b); out += two; }
  return out;
}

static std::string exam_list(const std::string& exams) { return ",\"exams\":" + exams; }
static std::string course(const std::string& songs_json, const std::string& exams = "[{\"type\":\"gauge\",\"range\":\"more\",\"value\":[100]}]", const std::string& extra = "",
                          const std::string& id = "test") {
  return "{\"format\":1,\"id\":\"" + id + "\",\"title\":{\"ja\":\"十段\",\"en\":\"10th Dan\"},\"color\":3,\"songs\":" + songs_json + exam_list(exams) + extra + "}";
}
static std::string some(int count, const std::string& chart = "{\"course\":\"Oni\"}", const std::string& rest = ",\"title\":\"First\"") {
  std::string out = "[";
  for (int i = 0; i < count; ++i) out += (i ? ",{\"chart\":" : "{\"chart\":") + chart + rest + "}";
  return out + "]";
}

// One course on its own: a local file, or a server's official one fetched by code.
static DanCourse one(const std::string& json, int server = 0) {
  DanPages pages;
  DanCourse out = {};
  if (server) {
    const char* lists[3] = {};
    dan_build_pages(&pages, nullptr, lists, songs.data(), (int)songs.size());
    const int at = dan_insert(&pages, server, json.c_str(), songs.data(), (int)songs.size());
    if (at < 0) snprintf(out.error, sizeof out.error, "unreadable");
    else out = *pages.pages[server].courses[at];
  } else {
    const char* lists[3] = {};
    write(root + "/one/Dan/x.otdan.json", json);
    dan_build_pages(&pages, (root + "/one").c_str(), lists, songs.data(), (int)songs.size());
    if (pages.pages[0].count == 1) out = *pages.pages[0].courses[0];
  }
  dan_free_pages(&pages);
  return out;
}
static bool says(const std::string& json, const char* reason) {
  const DanCourse c = one(json);
  const bool found = strstr(c.error, reason) != nullptr;
  if (!found) printf("  \"%s\" for %s\n", c.error, reason);
  return found;
}

static void courses() {
  const DanCourse c = one(course(some(3), "[{\"type\":\"gauge\",\"range\":\"more\",\"value\":[100]},{\"type\":\"ok\",\"range\":\"less\",\"value\":[[30,15],null,[20]]}]"));
  CHECK(!c.error[0] && !strcmp(c.id, "test") && !strcmp(c.title, "10th Dan") && c.color == 3 && !c.server && c.song_count == 3);
  CHECK(c.exam_count == 2 && !c.exams[0].per_song && c.exams[0].course.red == 100 && c.exams[0].course.gold == 100);
  DanBorder b;
  CHECK(c.exams[1].type == DAN_OK && c.exams[1].less && c.exams[1].per_song);
  CHECK(dan_border(&c.exams[1], 0, &b) && b.gold == 15);
  CHECK(!dan_border(&c.exams[1], 1, &b));
  CHECK(dan_border(&c.exams[1], 2, &b) && b.red == 20 && b.gold == 20);

  const DanCourse w = one(course(some(1), "[{\"type\":\"bad\",\"range\":\"less\",\"value\":[5,9]},{\"type\":\"good\",\"range\":\"more\",\"value\":[500,400]},{\"type\":\"score\",\"range\":\"more\",\"value\":[9000,1]}]"));
  const int golds[3] = {1, 800, 9000};
  for (int i = 0; i < 3; ++i) CHECK(w.exams[i].course.gold == DAN_GOLD_FULL && dan_resolve(&w.exams[i], w.exams[i].course, 800).gold == golds[i]);

  CHECK(says("{\"format\":2,\"id\":\"x\",\"title\":\"x\",\"songs\":[]}", "format"));
  CHECK(says("{\"format\":1,\"title\":\"x\",\"songs\":[]}", "id"));
  CHECK(says("{\"format\":1,\"id\":\"x\",\"songs\":[]}", "title"));
  CHECK(says("{\"format\":1,\"id\":\"x\",\"title\":\"x\",\"songs\":[]}", "songs"));
  CHECK(says("not json", "JSON"));
  CHECK(says(course(some(4)), "at most 3"));
  CHECK(says(course(some(1), "[{\"type\":\"accuracy\",\"range\":\"more\",\"value\":[90]}]"), "type"));
  CHECK(says(course(some(1), "[{\"type\":\"bad\",\"range\":\"under\",\"value\":[9]}]"), "range"));
  CHECK(says(course(some(2), "[{\"type\":\"bad\",\"range\":\"less\",\"value\":[[9],[9],[9]]}]"), "per-song"));
  CHECK(says(course(some(1), "[{\"type\":\"bad\",\"range\":\"less\",\"value\":[1,2,3]}]"), "borders"));
  CHECK(says(course(some(2), "[{\"type\":\"gauge\",\"range\":\"more\",\"value\":[[80],[90]]}]"), "gauge"));
  CHECK(says(course(some(1, "{\"course\":\"Oni\"}", "")), "sha256"));
  CHECK(says(course(some(1, "{\"course\":\"Tower\"}")), "course"));
  CHECK(says("{\"id\":\"x\",\"title\":\"x\",\"color\":[3],\"songs\":" + some(1) + "}", "type"));
  CHECK(says("{\"id\":\"x\",\"title\":\"x\",\"format\":{},\"songs\":" + some(1) + "}", "type"));
  CHECK(says(course(some(1, "{}", ",\"title\":\"First\",\"hidden\":{}")), "type"));
  CHECK(says(course(some(1), "[{\"type\":\"score\",\"range\":\"more\",\"value\":[3000000000]}]"), "integers"));
  CHECK(says(course(some(1), "[{\"type\":\"bad\",\"range\":\"less\",\"value\":[0]}]"), "at least 1"));

  const DanCourse n = one(course(some(1, "{\"id\":42,\"course\":2}", ""), "[]", ",\"rewards\":{\"dan\":20},\"official\":true,\"code\":\"ab12cd\""), 1);
  CHECK(!strcmp(n.songs[0].id, "42") && n.songs[0].course == 2 && n.rank == 20 && n.official && !strcmp(n.code, "AB12CD"));
  CHECK(one(course(some(1), "[]", ",\"rewards\":{\"dan\":20}")).rank == -1);
  CHECK(one(course(some(1)), 1).error[0]);  // a server's songs need an id
}

static void finding() {
  const std::string first = sha256(songlib_text(root + "/lib/first.tja")), second(64, '2');
  std::string upper = first;
  for (char& c : upper) c = (char)toupper(c);
  DanCourse c = one(course("[{\"chart\":{\"sha256\":\"" + upper + "\"}},{\"chart\":{\"sha256\":\"" + second + "\"},\"title\":\"Second\"}]"));
  CHECK(!c.error[0] && !strcmp(c.songs[0].song.title, "First") && !strcmp(c.songs[1].song.title, "Second"));
  CHECK(c.songs[0].song.courses[c.songs[0].slot].level == 10);
  c = one(course("[{\"chart\":{\"sha256\":\"" + second + "\"},\"title\":\"Nowhere\"}]"));
  CHECK(!strcmp(c.error, "找不到歌曲：Nowhere"));
  c = one(course("[{\"chart\":{\"sha256\":\"" + first + "\",\"course\":\"Easy\"},\"title\":\"First\"}]"));
  CHECK(!strcmp(c.error, "没有简单谱面：First"));

  c = one(course(some(1, "{\"id\":\"42\",\"side\":\"single\"}", "")), 1);
  CHECK(!c.error[0] && c.songs[0].song.courses[c.songs[0].slot].level == 9);
  CHECK(!strcmp(one(course(some(1, "{\"id\":\"43\"}", "")), 1).error, "找不到歌曲：43"));
  CHECK(!strcmp(one(course(some(1, "{\"id\":\"42\"}", "")), 2).error, "找不到歌曲：42"));
  CHECK(!strcmp(one(course(some(1, "{\"id\":\"42\"}", ",\"available\":false")), 1).error, "歌曲已变更：42"));
  CHECK(!strcmp(one(course(some(1, "{\"id\":\"42\",\"side\":\"p2\"}", "")), 1).error, "没有魔王谱面：42"));
  CHECK(!strcmp(one(course(some(1, "{\"id\":\"42\",\"course\":\"Hard\"}", "")), 1).error, "没有困难谱面：42"));
}

static void pages() {
  mkdir((root + "/two").c_str(), 0755);
  mkdir((root + "/two/Dan").c_str(), 0755);
  mkdir((root + "/two/Dan/sub").c_str(), 0755);
  write(root + "/two/Dan/a.otdan.json", "\xEF\xBB\xBF" + course(some(1)));
  write(root + "/two/Dan/sub/broken.otdan.json", "{");
  write(root + "/two/Dan/ignored.json", course(some(1)));
  const auto ranked = [](const char* id, int rank, bool official = true) {
    return course(some(1, "{\"id\":\"42\"}", ""), "[]", (rank ? ",\"rewards\":{\"dan\":" + std::to_string(rank) + "}" : "") + (official ? ",\"official\":true" : ""), id);
  };
  const std::string list = "{\"dans\":[" + ranked("2dan", 12) + "," + ranked("other-a", 0) + "," + ranked("hidden", 0, false) + "," + ranked("1dan", 11) + "," +
                           ranked("tatsujin", 24) + ",{\"id\":\"bad\"}," + ranked("other-b", 0) + "," + ranked("10dan", 20) + "]}";
  const char* lists[3] = {nullptr, list.c_str(), nullptr};
  DanPages p;
  dan_build_pages(&p, (root + "/two").c_str(), lists, songs.data(), (int)songs.size());
  const auto ids = [&](int page) {
    std::string out;
    for (int i = 0; i < p.pages[page].count; ++i) out += std::string(p.pages[page].courses[i]->id) + " ";
    return out;
  };
  CHECK(ids(0) == "test broken " && !p.pages[0].courses[0]->error[0] && p.pages[0].courses[1]->error[0]);
  CHECK(ids(1) == "1dan 2dan 10dan tatsujin other-a other-b gaiden ");
  CHECK(ids(2) == "gaiden " && p.pages[2].courses[0]->gaiden && !p.pages[2].courses[0]->error[0] && p.pages[2].courses[0]->color == 6);
  CHECK(p.rank_max == 24);
  CHECK(dan_insert(&p, 1, ranked("77", 0, false).c_str(), songs.data(), (int)songs.size()) == 6);
  CHECK(ids(1) == "1dan 2dan 10dan tatsujin other-a other-b 77 gaiden ");
  CHECK(dan_insert(&p, 1, ranked("10dan", 20).c_str(), songs.data(), (int)songs.size()) == 2 && p.pages[1].count == 8);
  CHECK(dan_insert(&p, 1, "{}", songs.data(), (int)songs.size()) == -1);
  dan_free_pages(&p);

  char code[7];
  CHECK(dan_clean_code(" ab12cd ", code) && !strcmp(code, "AB12CD"));
  CHECK(dan_clean_code("AB-12-CD", code) && !strcmp(code, "AB12CD"));
  CHECK(!dan_clean_code("AB12C", code) && !dan_clean_code("AB12CDE", code) && !dan_clean_code("ＡＢ１２ＣＤ", code) && !dan_clean_code("", code));
}

static DanExam exam(int type, int less) {
  DanExam e = {};
  e.type = type;
  e.less = less;
  return e;
}

static void exams() {
  const DanExam gauge = exam(DAN_GAUGE, 0), bad = exam(DAN_BAD, 1);
  const DanBorder full = {100, 100}, l = {10, 5};
  CHECK(dan_tier(&gauge, full, 99) == 0 && dan_tier(&gauge, full, 100) == 2 && dan_tier(&gauge, DanBorder{80, 100}, 90) == 1);
  CHECK(dan_tier(&bad, l, 10) == 0 && dan_tier(&bad, l, 5) == 1 && dan_tier(&bad, l, 4) == 2);
  CHECK(dan_bar(&gauge, full, 0, 0, 0, 0) == DAN_BAR_EMPTY);
  CHECK(dan_bar(&gauge, full, 30, 0, 0, 0) == DAN_BAR_UP_50);
  CHECK(dan_bar(&gauge, full, 80, 0, 0, 0) == DAN_BAR_UP_80);
  CHECK(dan_bar(&gauge, full, 100, 1, 0, 0) == DAN_BAR_MAX);
  CHECK(dan_bar(&bad, l, 0, 0, 0, 0) == DAN_BAR_MAX);
  CHECK(dan_bar(&bad, l, 0, 1, 0, 0) == DAN_BAR_DOWN_100);
  CHECK(dan_bar(&bad, l, 0, 1, 1, 0) == DAN_BAR_MAX_SOON);
  CHECK(dan_bar(&bad, l, 0, 1, 1, 1) == DAN_BAR_MAX_SOON2);
  CHECK(dan_bar(&bad, l, 6, 1, 0, 0) == DAN_BAR_UP_80);
  CHECK(dan_bar(&bad, l, 8, 1, 0, 0) == DAN_BAR_DOWN_80);
  CHECK(dan_bar(&bad, l, 10, 1, 0, 0) == DAN_BAR_EMPTY);
  char text[32];
  dan_caption(&gauge, 100, text, sizeof text);
  CHECK(!strcmp(text, "100 ％以上"));
  dan_caption(&bad, 5, text, sizeof text);
  CHECK(!strcmp(text, "少于 5"));
}

static DanCourse run_course;
static DanProgress progress(const std::string& exams, int count = 3) {
  run_course = one(course(some(count), exams));
  CHECK(!run_course.error[0]);
  const int notes[3] = {100, 100, 100};
  DanProgress p;
  dan_progress_start(&p, &run_course, notes);
  return p;
}
static DanStats stats(int good, int ok = 0, int bad = 0, int combo = 0, int rolls = 0, int score = 0) {
  DanStats s = {};
  s.good = good; s.ok = ok; s.bad = bad; s.max_combo = combo; s.rolls = rolls; s.score = score;
  return s;
}
static int update(DanProgress* p, const DanStats& s, int gauge = 0) { return dan_progress_update(p, &s, gauge); }

static void runs() {
  DanView v;
  DanProgress p = progress("[{\"type\":\"bad\",\"range\":\"less\",\"value\":[3,1]}]");
  CHECK(!update(&p, stats(0, 0, 2)));
  dan_view(&p, 0, 1, &v);
  CHECK(v.counter == 1);
  CHECK(update(&p, stats(0, 0, 3)) == 1 && p.failed[0]);
  CHECK(!update(&p, stats(0, 0, 4)));

  p = progress("[{\"type\":\"good\",\"range\":\"more\",\"value\":[250,300]}]");
  for (int good : {50, 100}) {
    update(&p, stats(good));
    CHECK(!dan_progress_end_song(&p));
    dan_progress_next(&p);
  }
  CHECK(dan_total(&p).good == 150);
  update(&p, stats(90));
  CHECK(dan_progress_end_song(&p) == 1 && !dan_verdict(&p));

  p = progress("[{\"type\":\"combo\",\"range\":\"more\",\"value\":[[50],null,[80]]}]");
  for (int combo : {60, 1}) {
    update(&p, stats(0, 0, 0, combo));
    CHECK(!dan_progress_end_song(&p));
    dan_progress_next(&p);
  }
  update(&p, stats(0, 0, 0, 70));
  dan_view(&p, 0, 1, &v);
  CHECK(v.red == 80 && v.song_counter[0] == 60 && v.song_counter[1] == 0 && v.song_counter[2] == 70);
  CHECK(dan_progress_end_song(&p) == 1);

  const auto play = [](const DanStats (&songs_played)[3], int gauge) {
    DanProgress q = progress("[{\"type\":\"gauge\",\"range\":\"more\",\"value\":[80,100]},{\"type\":\"bad\",\"range\":\"less\",\"value\":[[5,1],[5,1],[5,1]]}]");
    for (int i = 0; i < 3; ++i) {
      update(&q, songs_played[i], gauge);
      dan_progress_end_song(&q);
      if (i < 2) dan_progress_next(&q);
    }
    return dan_verdict(&q);
  };
  const DanStats clean = stats(100);
  CHECK(play({clean, clean, clean}, 100) == 6);
  CHECK(play({clean, stats(99, 1), clean}, 100) == 5);
  CHECK(play({clean, stats(99, 0, 1), clean}, 100) == 1);
  CHECK(play({clean, clean, clean}, 90) == 3);
  CHECK(play({clean, clean, clean}, 79) == 0);
  DanStats mined = clean;
  mined.mines = 1;
  CHECK(play({clean, mined, clean}, 100) == 4);

  p = progress("[{\"type\":\"bad\",\"range\":\"less\",\"value\":[[1],[9],[9]]}]");
  update(&p, stats(99, 0, 1), 100);
  CHECK(!dan_progress_end_song(&p) && p.failed[0] && p.ended && !dan_verdict(&p));
  p = progress("[]", 1);
  update(&p, stats(100), 100);
  dan_progress_end_song(&p);
  CHECK(!dan_verdict(&p));

  p = progress("[{\"type\":\"score\",\"range\":\"more\",\"value\":[1000]},{\"type\":\"hits\",\"range\":\"more\",\"value\":[10]}]", 2);
  update(&p, stats(3, 1, 0, 4, 2, 400));
  dan_progress_end_song(&p);
  dan_progress_next(&p);
  update(&p, stats(2, 0, 0, 6, 0, 700));
  CHECK(dan_value(&p, &run_course.exams[0], -1) == 1100 && dan_value(&p, &run_course.exams[1], -1) == 8 && dan_total(&p).max_combo == 6);

  p = progress("[{\"type\":\"bad\",\"range\":\"less\",\"value\":[5,2]}]");
  update(&p, stats(0, 0, 3));
  dan_progress_end_song(&p);
  dan_progress_next(&p);
  dan_view(&p, 0, 1, &v);
  CHECK(v.counter == 2 && v.gold == 2);
  CHECK(update(&p, stats(0, 0, 2)) == 1 && !dan_progress_end_song(&p) && p.ended && !dan_verdict(&p));

  p = progress("[{\"type\":\"ok\",\"range\":\"less\",\"value\":[[9],null,[9]]}]");
  update(&p, clean, 100);
  dan_view(&p, 0, 1, &v);
  CHECK(v.has_border);
  dan_progress_end_song(&p);
  dan_progress_next(&p);
  dan_view(&p, 0, 1, &v);
  CHECK(!v.has_border);
  update(&p, stats(99, 1), 100);
  dan_progress_end_song(&p);
  dan_progress_next(&p);
  update(&p, clean, 100);
  dan_progress_end_song(&p);
  CHECK(p.ended && dan_verdict(&p) == 5);
}

static void records() {
  const std::string path = root + "/dan.jsonl";
  const std::string exams_text = "[{\"type\":\"gauge\",\"range\":\"more\",\"value\":[100]},{\"type\":\"ok\",\"range\":\"less\",\"value\":[[10],[10]]},{\"type\":\"combo\",\"range\":\"more\",\"value\":[50]}]";
  const auto attempt = [&](const std::vector<DanStats>& played, int gauge, int verdict) {
    DanProgress p = progress(exams_text, 2);
    for (size_t i = 0; i < played.size(); ++i) {
      if (i) dan_progress_next(&p);
      update(&p, played[i], gauge);
    }
    return dan_save(path.c_str(), &p, verdict, gauge * 100);
  };
  CHECK(!attempt({stats(90, 7, 0, 40, 0, 500000), stats(90, 3, 0, 44, 0, 400000)}, 99, 1).attempts);
  const DanBest before = attempt({stats(1, 2, 0, 60, 0, 950000)}, 50, 0);
  CHECK(before.attempts == 1 && before.verdict == 1 && before.score == 900000);
  const DanBest best = dan_best(path.c_str(), &run_course);
  CHECK(best.verdict == 1 && best.score == 950000 && best.arrival == 2 && best.attempts == 2);
  DanExamBests bests;
  dan_exam_bests(path.c_str(), &run_course, &bests);
  CHECK(bests.has[0][0] && bests.value[0][0] == 99);
  CHECK(bests.value[1][0] == 2 && bests.value[1][1] == 3 && bests.value[2][0] == 60);
  const std::string key = run_course.key;
  const DanCourse changed = one(course(some(2), "[{\"type\":\"gauge\",\"range\":\"more\",\"value\":[90]}]"));
  CHECK(key != changed.key && !dan_best(path.c_str(), &changed).attempts);
  dan_exam_bests(path.c_str(), &changed, &bests);
  CHECK(!bests.has[0][0]);
}

static bool near(double a, double b) { return fabs(a - b) < 1e-6; }

static void menus() {
  DanSelect f;
  dan_select_start(&f, 3, 0);
  CHECK(dan_select_move(&f, -1, 0) && f.selected == 2);
  CHECK(dan_select_move(&f, 1, 10) && dan_select_move(&f, 1, 20) && f.selected == 1);
  CHECK(dan_select_open(&f, 1000) && f.cursor == DAN_CHOICE_NO && !dan_select_move(&f, 1, 1010));
  CHECK(!dan_select_choice(&f, -1, 1400) && dan_select_decide(&f, 1400) == -1);
  CHECK(dan_select_choice(&f, -1, 1500) && f.cursor == DAN_CHOICE_YES);
  dan_select_choice(&f, -1, 1510);
  CHECK(!dan_select_choice(&f, -1, 1520) && dan_select_decide(&f, 1530) == DAN_CHOICE_OPTION && f.phase == DAN_OPTIONS && !dan_select_back(&f));
  f.phase = DAN_CONFIRM;
  dan_select_choice(&f, 1, 1600);
  CHECK(dan_select_decide(&f, 1610) == DAN_CHOICE_YES && f.phase == DAN_STARTED);
  dan_select_start(&f, 1, 0);
  dan_select_open(&f, 0);
  CHECK(dan_select_decide(&f, 600) == DAN_CHOICE_NO && f.phase == DAN_BROWSING);
  dan_select_open(&f, 700);
  CHECK(dan_select_back(&f) && f.phase == DAN_BROWSING && dan_select_back(&f) && f.phase == DAN_LEFT);
  dan_select_start(&f, 3, 7);
  CHECK(f.selected == 1);

  DanResult r = {};
  r.songs = 3; r.digits = 7; r.rows = 3; r.gauge_value = 100; r.travel[1] = 1; r.travel[2] = 0.25;
  dan_result_start(&r, 0);
  const double start = 94 * DAN_FRAME_MS, number = 10 * DAN_FRAME_MS + 500;
  CHECK(near(r.totals_start, start) && near(r.totals_end, start + 3500) && near(r.row[0].number, start + 2500 + number - 500));
  CHECK(near(r.row[1].land, r.totals_end + 200) && near(r.row[1].fill_ms, 200 * DAN_LUA_FRAME_MS));
  CHECK(near(r.row[2].land, r.row[1].number + 60 * DAN_LUA_FRAME_MS) && near(r.row[2].fill_ms, 50 * DAN_LUA_FRAME_MS));
  CHECK(near(r.stamp_at, r.row[2].number + 60 * DAN_LUA_FRAME_MS + 500) && near(r.voice_at - r.stamp_at, 89 * DAN_FRAME_MS));
  CHECK(!dan_result_hit(&r, 100) && dan_result_hit(&r, 600) && r.phase == DAN_RESULT_SONGS);
  CHECK(dan_result_songs_time(&r, 600) >= dan_result_land(2) + 22 * DAN_FRAME_MS && !dan_result_hit(&r, 700));
  dan_result_hit(&r, 1100);
  CHECK(r.phase == DAN_RESULT_TOTALS);
  int landed;
  CHECK(dan_result_gauge(&r, start + 1000, &landed) == 40 && !landed);
  CHECK(dan_result_gauge(&r, start + 2500, &landed) == 100 && landed);
  CHECK(near(dan_result_share(&r, 1, r.row[1].fill + r.row[1].fill_ms / 2), 0.5));
  CHECK(dan_roll_digit(7, 1, 100) == -1 && dan_roll_digit(7, 0, 900) == 7 && dan_roll_digit(7, 1, -1) == 7);
  CHECK(dan_roll_digit(7, 1, 600) >= 0 && dan_roll_digit(7, 1, 600) <= 9);
  dan_result_hit(&r, 1200 + start);
  CHECK(r.skipped && dan_result_share(&r, 2, 1200 + start) == 1 && dan_result_roll(&r, 1200 + start) == -1);
  CHECK(near(r.stamp_at, 100 + start + 500));

  memset(&r, 0, sizeof r);
  r.songs = r.digits = r.celebrates = r.congratulates = 1;
  r.gauge_row = -1;
  dan_result_start(&r, 0);
  dan_result_hit(&r, 600);
  dan_result_hit(&r, 1100);
  const double stamp = 1100 + r.stamp_at;
  CHECK(!dan_result_hit(&r, stamp + 100));
  dan_result_hit(&r, stamp + 600);
  CHECK(r.phase == DAN_RESULT_CELEBRATING && !dan_result_hit(&r, stamp + 3600));
  dan_result_hit(&r, stamp + 4100);
  CHECK(r.phase == DAN_RESULT_CONGRATS && !dan_result_hit(&r, stamp + 6600));
  CHECK(dan_result_update(&r, stamp + 4100 + 899 * DAN_FRAME_MS + 180 * DAN_LUA_FRAME_MS + 1) && r.phase == DAN_RESULT_LEFT);
  r.celebrates = 0;
  r.congratulates = 1;
  dan_result_start(&r, 0);
  CHECK(!r.congratulates);

  const DanExam less = exam(DAN_BAD, 1), more = exam(DAN_GOOD, 0);
  DanView v = {};
  v.progress = 0.8f;
  CHECK(fabs(dan_travel(&less, &v, 1) - 0.2) < 1e-6 && fabs(dan_travel(&more, &v, 1) - 0.8) < 1e-6);
  DanExam each = more;
  each.per_song = 1;
  v.song_progress[0] = 0.3f;
  v.song_progress[1] = 0.9f;
  CHECK(fabs(dan_travel(&each, &v, 2) - 0.9) < 1e-6);
  CHECK(near(dan_fill_progress(&less, 0.8, 0), 1) && near(dan_fill_progress(&more, 0.8, 0.5), 0.4));
  CHECK(dan_fill_bar(0) == DAN_BAR_EMPTY && dan_fill_bar(0.3) == DAN_BAR_UP_50 && dan_fill_bar(0.7) == DAN_BAR_UP_80 && dan_fill_bar(1) == DAN_BAR_UP_100);
  const int ranks[5][3] = {{0, 10, 11}, {1, 9, 11}, {11, 10, 12}, {20, 9, 12}, {24, 16, 17}};
  int glyphs[2];
  for (const auto& rank : ranks) CHECK(dan_rank_glyphs(rank[0], glyphs) && glyphs[0] == rank[1] && glyphs[1] == rank[2]);
  CHECK(!dan_rank_glyphs(-1, glyphs) && !strcmp(dan_rank_name(11), "初段") && !strcmp(dan_verdict_name(6), "金合格・全良"));
  float y, alpha;
  dan_best_pill(5, &y, &alpha);
  CHECK(y == 24 && alpha == 0);
  dan_best_pill(52, &y, &alpha);
  CHECK(y == 0 && alpha == 1);
}

// DanCourse.Title(language), DanCourseResolver: a course is called, and what is wrong with it said, in the language it is
// read in; its songs are found by what their charts call them.
static void languages() {
  const char* const TITLES[LANGUAGES] = {"10th Dan", "十段", "10th Dan"};  // none in Chinese: English comes next
  const char* const MISSING[LANGUAGES] = {"Song not found: Nowhere", "曲が見つかりません: Nowhere", "找不到歌曲：Nowhere"};
  const char* const NO_CHART[LANGUAGES] = {"No Hard chart: Named", "むずかしいの譜面がありません: Named", "没有困难谱面：Named"};
  const char* const GAUGE[LANGUAGES] = {"90% or more", "90 ％以上", "90 ％以上"}, *const LESS[LANGUAGES] = {"under 5", "5 未満", "少于 5"};
  const char* const BOARDS[LANGUAGES] = {"Local", "ローカル", "本地"};
  mkdir((root + "/named").c_str(), 0755);
  const std::string chart = "TITLE:Named\nTITLEEN:An English name\nTITLEJA:日本語の名前\nBPM:120\nCOURSE:Oni\nLEVEL:10\n#START\n1111,\n#END\n";
  write(root + "/named/a.tja", chart);
  static OtpvFolder folders[OTPV_MAX_FOLDERS];
  int folder_count;
  std::vector<OtpvSongEntry> before = songs;
  songs.assign(100, OtpvSongEntry());
  songs.resize((size_t)songlib_scan((root + "/named").c_str(), songs.data(), 100, folders, &folder_count));
  for (int lang = 0; lang < LANGUAGES; ++lang) {
    lang_set((Lang)lang);
    songlib_name_songs(songs.data(), (int)songs.size());
    const DanCourse found = one(course(some(1, "{\"course\":\"Oni\"}", ",\"title\":\"Named\"")));
    CHECK(!found.error[0] && !strcmp(found.title, TITLES[lang]));
    CHECK(!strcmp(one(course(some(1, "{\"course\":\"Oni\"}", ",\"title\":\"Nowhere\""))).error, MISSING[lang]));
    CHECK(!strcmp(one(course(some(1, "{\"sha256\":\"" + sha256(chart) + "\",\"course\":\"Hard\"}", ",\"title\":\"Named\""))).error, NO_CHART[lang]));
    char text[64];
    DanExam e = exam(DAN_GAUGE, 0);
    e.course.red = 90;
    dan_caption(&e, 90, text, sizeof text);
    CHECK(!strcmp(text, GAUGE[lang]));
    e = exam(DAN_BAD, 1);
    dan_caption(&e, 5, text, sizeof text);
    CHECK(!strcmp(text, LESS[lang]));
    CHECK(!strcmp(dan_page_title(0), BOARDS[lang]) && !strcmp(dan_page_title(1), "Fanmade"));
    CHECK(!strcmp(dan_rank_name(11), "初段"));
  }
  lang_set(LANG_ZH);
  songlib_free_search(songs.data(), (int)songs.size());
  songs = before;
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  root = argv[1];
  for (const char* dir : {"", "/lib", "/one", "/one/Dan"}) mkdir((root + dir).c_str(), 0755);
  const std::string chart = "\nBPM:120\nCOURSE:Oni\nLEVEL:10\n#START\n1111,\n#END\n";
  write(root + "/lib/first.tja", "TITLE:First" + chart);
  write(root + "/lib/second.tja", "TITLE:Second" + chart);
  songs.resize(100);
  static OtpvFolder folders[OTPV_MAX_FOLDERS];
  int folder_count;
  songs.resize((size_t)songlib_scan((root + "/lib").c_str(), songs.data(), 100, folders, &folder_count));
  OtpvSongEntry online = {};
  online.server = 1;
  strcpy(online.online_id, "42");
  strcpy(online.title, "Online");
  online.builtin_idx = -1;
  online.num_courses = 1;
  songlib_set_course(&online.courses[0], 3, 9, "net:42|Oni");
  songs.push_back(online);

  courses();
  finding();
  pages();
  exams();
  runs();
  records();
  menus();
  languages();
  songlib_free_search(songs.data(), (int)songs.size());
  printf("%d checks, %d failed\n", checks, failures);
  return failures != 0;
}
