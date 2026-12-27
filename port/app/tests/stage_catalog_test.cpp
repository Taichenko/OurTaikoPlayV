// Which backdrop a play gets, and the catalogs it is chosen from (stage_catalog.cpp, stage_library.cpp), by what
// upstream's own tests expect of them (StageCatalogTests, StageLibraryTests).
//   stage_catalog_test <empty folder> <stage dir>
#include <sys/stat.h>
#include <utime.h>

#include <cstdio>
#include <cstring>
#include <ctime>
#include <set>
#include <string>
#include <vector>

#include "../src/otanim.h"
#include "../src/stage.h"
#include "../src/stage_library.h"

using namespace stage;

static int checks, failures;
#define CHECK(c)                                                     \
  do {                                                               \
    ++checks;                                                        \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } \
  } while (0)

static std::string root, game;
typedef std::vector<std::string> Asked;

static Catalog::Random seeded(unsigned seed) {
  return [seed](unsigned n) mutable { return (seed = seed * 1103515245u + 12345u) / 65536u % n; };
}

static std::vector<Set> sets(const std::vector<std::string>& names) {
  std::vector<Set> out;
  for (std::string name : names) {
    Set set;
    if (name.back() == '*') set.pooled = false, name.pop_back();
    set.name = name;
    out.push_back(set);
  }
  return out;
}

static Pack pack(const std::string& preset, const std::vector<std::pair<Part, std::string>>& parts) {
  Pack p;
  p.preset = preset;
  for (const auto& [part, name] : parts) p.parts[part] = name;
  return p;
}

// Names ending in * are a preset's only, out of the pool.
static Catalog made() {
  Catalog c;
  c.sets[HEADER] = sets({"h0", "h1", "h2", "miku*", "dojo*"});
  c.sets[SCENE] = sets({"s0", "s1", "miku*"});
  c.sets[CLEAR] = sets({"c0", "c1"});
  c.sets[DANCERS] = sets({"t0", "t1", "miku*"});
  c.sets[DANCERS][2].lead_first = true;
  c.sets[FOOTER] = sets({"f0", "miku*"});
  c.sets[CROWD] = sets({"w0", "w1"});
  c.sets[RENDA] = sets({"r0", "r1", "r2"});
  c.packs = {pack("MIKU", {{HEADER, "miku"}, {SCENE, "miku"}, {CLEAR, "c1"}, {DANCERS, "miku"}, {FOOTER, "-"}}),
             pack("DAN", {{HEADER, "dojo"}, {SCENE, "s0"}, {CLEAR, "-"}, {DANCERS, "-"}, {FOOTER, "-"}, {CROWD, "-"}, {RENDA, "-"}})};
  return c;
}

static void choosing() {
  Catalog c = made();
  {  // AChartThatNamesNoBackdropGetsEachPartDrawnFromThePool
    std::set<std::string> seen[PARTS];
    const auto random = [state = 7u](unsigned n) mutable { return (state = state * 1103515245u + 12345u) / 65536u % n; };
    Catalog::Random shared = random;
    for (int i = 0; i < 400; ++i) {
      const Choice choice = c.choose(i % 2 ? Asked{"NOSUCH"} : Asked{}, Mode::SINGLE, std::ref(shared));
      CHECK(choice.preset.empty());
      for (int k = 0; k < PARTS; ++k) seen[k].insert(choice.parts[k]);
    }
    const auto is = [&](Part part, const std::set<std::string>& names) { return seen[part] == names; };
    CHECK(is(HEADER, {"h0", "h1", "h2"}) && is(SCENE, {"s0", "s1"}) && is(CLEAR, {"c0", "c1"}) && is(DANCERS, {"t0", "t1"}));
    CHECK(is(FOOTER, {"f0"}) && is(CROWD, {"w0", "w1"}) && is(RENDA, {"r0", "r1", "r2"}));
  }
  {  // AScenePresetGetsItsPack
    std::set<std::string> seen;
    Catalog::Random shared = seeded(3);
    for (int i = 0; i < 100; ++i) {
      const Choice choice = c.choose({i % 2 ? " miku " : "MIKU"}, Mode::SINGLE, std::ref(shared));
      CHECK(choice.preset == "MIKU" && choice.parts[HEADER] == "miku" && choice.parts[SCENE] == "miku" && choice.parts[CLEAR] == "c1");
      CHECK(choice.parts[DANCERS] == "miku" && choice.parts[FOOTER].empty());
      seen.insert(choice.parts[CROWD] + " " + choice.parts[RENDA]);
    }
    CHECK(seen.size() == 6);
  }
  {  // TheNearestPresetTheCatalogHasDecides
    c.packs.push_back(pack("SOLO", {{HEADER, "h2"}}));
    const auto chosen = [&](Mode mode, const Asked& asked) { return c.choose(asked, mode, seeded(1)).preset; };
    CHECK(chosen(Mode::SINGLE, {"MIKU", "SOLO", "DAN"}) == "MIKU");
    CHECK(chosen(Mode::SINGLE, {"SOLO", "MIKU"}) == "SOLO");
    CHECK(chosen(Mode::SINGLE, {"nothing", "", " solo ", "MIKU"}) == "SOLO");
    CHECK(chosen(Mode::SINGLE, {"nothing", "nor this"}).empty());
    CHECK(chosen(Mode::SINGLE, {}).empty());
    CHECK(chosen(Mode::DAN, {"MIKU"}) == "DAN");
    CHECK(chosen(Mode::PRACTICE, {"nothing", "MIKU"}) == "MIKU");
  }
  {  // TheDojoAndPracticeAskForTheirOwnSets
    const Choice dan = c.choose({"MIKU"}, Mode::DAN, seeded(1));
    CHECK(dan.parts[HEADER] == "dojo" && dan.parts[SCENE] == "s0" && dan.parts[CLEAR] == "-");
    CHECK(dan.parts[DANCERS].empty() && dan.parts[FOOTER].empty() && dan.parts[CROWD].empty() && dan.parts[RENDA].empty());
    c.packs.push_back(pack("PRACTICE", {{HEADER, "h2"}, {DANCERS, "-"}}));
    const Choice practice = c.choose({"MIKU"}, Mode::PRACTICE, seeded(1));
    CHECK(practice.preset == "PRACTICE" && practice.parts[HEADER] == "h2" && practice.parts[DANCERS].empty());
  }
  {  // TwoPlayersGetOnlyTheHeadersAndTheDrumrollEffect
    const Choice two = c.choose({"MIKU"}, Mode::DOUBLE, seeded(1));
    CHECK(two.preset == "MIKU" && two.two && two.parts[HEADER] == "miku" && !two.parts[RENDA].empty());
    CHECK(two.parts[SCENE].empty() && two.parts[CLEAR].empty() && two.parts[DANCERS].empty() && two.parts[FOOTER].empty() && two.parts[CROWD].empty());
    const auto files = c.files(two);
    CHECK(files.size() == 3 && files[0].second == "miku" && files[1].second == "miku_2p" && files[1].second != c.main_file(HEADER, "miku"));
    c.packs[0].single_only = true;
    CHECK(c.choose({"MIKU", "SOLO"}, Mode::DOUBLE, seeded(1)).preset == "SOLO" && c.choose({"MIKU", "SOLO"}, Mode::SINGLE, seeded(1)).preset == "MIKU");
  }
}

static std::string wrong(const std::string& text) {
  try {
    Catalog::read(text);
  } catch (const Wrong& w) {
    return w.what();
  }
  return "";
}
static bool begins(const std::string& s, const std::string& with) { return s.compare(0, with.size(), with) == 0; }
static bool has_in(const std::string& s, const std::string& some) { return s.find(some) != std::string::npos; }

static void reading() {  // ACatalogSaysWhatIsWrongAndWhere
  CHECK(begins(wrong("{ presets: "), "it is not JSON"));
  CHECK(has_in(wrong("{}"), "\"version\" is missing"));
  CHECK(has_in(wrong("{\"version\": 99}"), "reads up to 1"));
  CHECK(wrong("{\"version\": 1, \"presets\": []}") == "presets must be { ... }");
  CHECK(wrong("{\"version\": 1, \"presets\": {\"A\": {\"header\": 3}}}") == "presets.A.header must be a name in quotes");
  CHECK(wrong("{\"version\": 1, \"presets\": {\"A\": {\"soloOnly\": \"yes\"}}}") == "presets.A.soloOnly must be true or false");
  CHECK(begins(wrong("{\"version\": 1, \"sets\": {\"header\": {\"x\": true}}}"), "sets.header.x must be { ... }"));
  CHECK(wrong("{\"version\": 1, \"sets\": {\"dancers\": {\"x\": {\"members\": 9}}}}") == "sets.dancers.x.members must be 1 to 5");
  CHECK(begins(wrong("{\"version\": 1, \"sets\": {\"dancers\": {\"x\": {\"dance\": 100, \"leave\": 50}}}}"), "sets.dancers.x: leave must come after dance"));
  CHECK(begins(wrong("{\"version\": 1, \"sets\": {\"renda\": {\"x\": {\"spread\": [1, 2]}}}}"), "sets.renda.x.spread must be [[x, y], ...]"));

  std::vector<std::string> warnings;
  const Catalog c = Catalog::read("\xEF\xBB\xBF{\n // mine\n \"version\": 1,\n"
      " \"presets\": { \"MINE\": { \"header\": \"a\", \"dancer\": \"b\", \"soloOnly\": true, } }, /* one preset */\n"
      " \"sets\": { \"header\": { \"a\": { \"random\": false, \"colour\": 1 } }, \"headers\": {} },\n \"note\": \"x // no comment\"\n}",
      [&](const std::string& w) { warnings.push_back(w); });
  CHECK(c.pack("mine") && c.pack("mine")->parts[HEADER] == "a" && c.pack("mine")->parts[DANCERS].empty() && c.pack("mine")->single_only);
  CHECK(c.sets[HEADER].size() == 1 && !c.sets[HEADER][0].pooled);
  CHECK(warnings.size() == 4);
  int known = 0, part = 0;
  for (const auto& w : warnings) {
    known += begins(w, "presets.MINE.dancer is not known here (known: header, scene, clear, dancers,");
    part += begins(w, "sets.headers is not a part");
  }
  CHECK(known == 1 && part == 1);
}

static std::string text_of(const std::string& path) {
  std::string text;
  CHECK(read_file(path, &text, 4u << 20));
  return text;
}
static void put(const std::string& path, const std::string& text) {
  make_folders(path.substr(0, path.rfind('/')));
  FILE* f = fopen(path.c_str(), "wb");
  fwrite(text.data(), 1, text.size(), f);
  fclose(f);
}
static void put_file(const std::string& path, const std::string& from) {
  std::string all;
  CHECK(read_file(game + "/" + from, &all, 64u << 20));
  put(path, all);
}

// Its clips, out of the first place whose file can be read, as stage.c goes about it.
static std::string drawn(Part part, const std::string& name) {
  char path[600];
  for (int place = -1; (place = stage_file(part, name.c_str(), place + 1, path, sizeof path)) >= 0;)
    if (Otanim* a = otanim_open_all(path, place ? OTANIM_HALVED : OTANIM_WHOLE, 1)) {
      std::string clips;
      for (int i = 0; i < otanim_clip_count(a); ++i) clips += std::string(otanim_clip_name(a, i)) + " ";
      otanim_free(a);
      return clips;
    }
  return "";
}

static void the_games() {  // ACatalogListsOnlyWhatIsThere, for the one the game carries
  const Catalog c = Catalog::read(text_of(game + "/catalog.json"), [](const std::string& w) { printf("%s\n", w.c_str()); CHECK(false); });
  CHECK(c.pack("dan") && c.pack("dan")->parts[HEADER] == "dojo" && c.pack("DAN")->parts[CLEAR] == "-");
  for (const auto& [part, set] : c.all()) {
    if (set == "tutorial") continue;  // of no use here, and not in the package
    CHECK(carries(part, set));
  }
  const Choice choice = c.choose({}, Mode::SINGLE, seeded(1));
  for (const auto& name : choice.parts) CHECK(!name.empty());
  CHECK(c.files(choice).size() == 11);
  CHECK(c.set(RENDA, "common_0")->spread[0] == std::make_pair(375.f, 15.f) && c.set(HEADER, "common_0")->sync_clear);
}

static void library() {
  const std::string mine = root + "/Stage", catalog_file = mine + "/catalog.json";
  // APlayersFileIsDrawnInPlaceOfTheGames
  CHECK(!catalog()->packs.empty());
  CHECK(has_in(text_of(mine + "/README.txt"), "Play backdrops of your own."));
  const std::string games = drawn(HEADER, "common_0"), dojo = drawn(HEADER, "dojo");
  CHECK(!games.empty() && !dojo.empty() && games != dojo);
  put_file(mine + "/header/common_0.otanim", "header/dojo.otanim");
  CHECK(drawn(HEADER, "common_0") == dojo);
  put(mine + "/header/common_0.otanim", "not an otanim");
  CHECK(drawn(HEADER, "common_0") == games);
  remove((mine + "/header/common_0.otanim").c_str());
  CHECK(drawn(HEADER, "common_0") == games);
  // A name is no way out of the folder.
  CHECK(player_file(HEADER, "../header/x").empty() && player_file(HEADER, "..").empty() && fetched_file(HEADER, "a\\b").empty());

  // APlayersCatalogAddsToTheGamesAndReplacesWhatItNames
  const size_t presets = catalog()->packs.size(), headers = catalog()->sets[HEADER].size();
  put(catalog_file, "{\"version\": 1, \"presets\": {\"MYSTAGE\": {\"header\": \"mine\", \"scene\": \"common_0\", \"clear\": \"-\", \"dancers\": \"-\"},"
                    "\"dan\": {\"header\": \"mine\"}}, \"sets\": {\"header\": {\"mine\": {\"random\": false}, \"loose\": {}}}}");
  auto c = catalog();
  CHECK(c->packs.size() == presets + 1 && c->sets[HEADER].size() == headers + 2);
  CHECK(c->pack("DAN")->parts[SCENE].empty());
  const Choice choice = c->choose({"mystage"}, Mode::SINGLE, seeded(1), has);
  CHECK(choice.preset == "MYSTAGE" && choice.parts[HEADER] == "mine" && choice.parts[SCENE] == "common_0" && choice.parts[CLEAR] == "-" && choice.parts[DANCERS].empty());
  StagePlan plan;
  plan_of(*c, choice, &plan);
  CHECK(!strcmp(plan.sets[STAGE_HEADER], "mine") && !plan.sets[STAGE_CLEAR][0] && plan.clear_none && !plan.members);
  CHECK(!has(HEADER, "loose") && has(HEADER, "common_0"));
  const auto loose = [&] {
    Catalog::Random shared = seeded(5);
    int n = 0;
    for (int i = 0; i < 200; ++i) n += c->choose({}, Mode::SINGLE, std::ref(shared), has).parts[HEADER] == "loose";
    return n;
  };
  CHECK(loose() == 0);
  put_file(mine + "/header/loose.otanim", "header/dojo.otanim");
  CHECK(has(HEADER, "loose") && loose() > 0 && drawn(HEADER, "loose") == dojo);
  // StageLibrary.PoolOf: what the player added is not in the draw of a room, whose others have not got it.
  CHECK(pool_of(0) == c && pool_of(7)->sets[HEADER].size() == headers && pool_of(7) != c);
  for (uint32_t seed = 1; seed < 200; ++seed) {
    const Choice shared = c->choose({}, Mode::DOUBLE, draw_of(seed), has, pool_of(seed).get()), again = c->choose({}, Mode::DOUBLE, draw_of(seed), has, pool_of(seed).get());
    CHECK(shared.parts == again.parts && shared.parts[HEADER] != "loose" && !shared.parts[HEADER].empty());
  }
  CHECK(c->choose({"mystage"}, Mode::SINGLE, draw_of(7), has, pool_of(7).get()).parts[HEADER] == "mine");  // but what a chart names it gets
  // A catalog that cannot be read leaves the game's own; put right, it is read again.
  put(catalog_file, "{ \"version\": 1, \"presets\": [] }");
  CHECK(catalog()->packs.size() == presets && !catalog()->pack("MYSTAGE") && catalog()->pack("DAN")->parts[SCENE] == "dojo");
  put(catalog_file, "{ \"version\": 1, \"presets\": { \"MYSTAGE\": {} } }");
  CHECK(catalog()->pack("MYSTAGE"));
  remove(catalog_file.c_str());
  CHECK(!catalog()->pack("MYSTAGE") && pool_of(7) == catalog());
}

// StageDraw.Of(seed).Random().Next(1000), as .NET 8 answers: the first six and the sixtieth.
static void seeds() {
  static const struct { uint32_t seed; unsigned first[6], last; } SAID[] = {
      {1u, {248, 110, 467, 771, 657, 432}, 488},          {2u, {771, 404, 165, 985, 109, 306}, 296},
      {3u, {293, 697, 864, 198, 560, 180}, 104},          {70u, {296, 356, 697, 499, 810, 731}, 260},
      {42u, {668, 140, 125, 522, 168, 262}, 628},         {2147483648u, {726, 817, 768, 558, 206, 558}, 679},
      {3000000000u, {203, 633, 733, 228, 812, 258}, 392}, {4294967295u, {248, 110, 467, 771, 657, 432}, 488}};
  for (const auto& one : SAID) {
    const Catalog::Random random = draw_of(one.seed);
    unsigned got = 0;
    for (int i = 0; i < 60; ++i) {
      got = random(1000);
      if (i < 6) CHECK(got == one.first[i]);
    }
    CHECK(got == one.last);
  }
}

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  root = argv[1];
  game = argv[2];
  stage_set_root(argv[2]);
  stage_library_start(argv[1]);
  choosing();
  seeds();
  reading();
  the_games();
  library();
  printf("%d checks, %d failed\n", checks, failures);
  return failures != 0;
}
