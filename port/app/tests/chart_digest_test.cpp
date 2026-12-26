// The digest of a chart (chart_digest.cpp): upstream's pinned hashes, its spelling of numbers, which block a seat
// plays, and what each option changes. The expected digests of whole charts are tja_upstream.py's, which reads all of
// upstream's own test files as upstream does.
//
// With --ask it answers tja_upstream.py instead. A line for each question:
//   file, course, seat, together, speed, inverse, display, OFFSET or -, flipped notes or -, a file for the text or -
#include "../src/chart_digest.cpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>

#include "../../src/tja/fraction.hpp"
#include "net.h"

#undef NDEBUG
#include <cassert>

// The hashes are the real ones (net_crypto.cpp), the network none.
bool net_start(const std::string&) { return false; }
void net_stop() {}
void net_log(const char*) {}
NetClient::NetClient() : handle_(nullptr) {}
NetClient::~NetClient() {}
NetReply NetClient::send(const NetRequest&, const std::atomic<bool>&) { return {}; }

static std::string read(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

static int answer() {
  for (std::string line; std::getline(std::cin, line);) {
    std::vector<std::string> f;
    std::stringstream fields(line);
    for (std::string one; std::getline(fields, one, '\t');) f.push_back(one);
    if (f.size() != 10) return 1;
    ChartDigestAsk ask;
    ask.course = std::stoi(f[1]);
    ask.seat = std::stoi(f[2]);
    ask.together = f[3] == "1";
    ask.speed = std::stoi(f[4]);
    ask.inverse = f[5] == "1";
    ask.display = f[6] == "1";
    const double offset = f[7] == "-" ? 0 : std::strtod(f[7].c_str(), nullptr);
    if (f[7] != "-") ask.offset_sec = &offset;
    std::stringstream flips(f[8] == "-" ? "" : f[8]);
    for (std::string one; std::getline(flips, one, ',');) ask.flipped.push_back(std::stoi(one));
    std::string text;
    const ChartDigest d = chart_digest(::read(f[0]), ask, f[9] == "-" ? nullptr : &text);
    if (f[9] != "-") std::ofstream(f[9], std::ios::binary) << text;
    std::cout << (d.ok ? d.digest + "\t" + d.hash : "refused\t" + d.refused) << std::endl;
  }
  return 0;
}

static void test_numbers() {
  static const struct { double v; const char* text; } CASES[] = {
      {0, "0"}, {-0.0, "0"}, {1, "1"}, {-1.5, "-1.5"}, {0.1 + 0.2, "0.30000000000000004"}, {1.0 / 3, "0.3333333333333333"},
      {5.1234567890123456, "5.123456789012345"}, {123456.789012, "123456.789012"}, {1e14, "100000000000000"}, {1e15, "1E+15"},
      {123456789012345680.0, "1.2345678901234568E+17"}, {1234567890123456.0, "1234567890123456"}, {0.0001, "0.0001"}, {0.00001, "1E-05"},
      {0.000012, "1.2E-05"}, {1e100, "1E+100"}, {INFINITY, "inf"}, {-INFINITY, "-inf"}, {NAN, "nan"}, {5e-324, "5E-324"}, {1e23, "1E+23"}};
  for (const auto& c : CASES) {
    if (chart_number(c.v) != c.text) printf("%.17g: %s, not %s\n", c.v, chart_number(c.v).c_str(), c.text);
    assert(chart_number(c.v) == c.text);
  }
}

static void test_fractions() {
  using ot::tja::Fraction;
  using ot::tja::Whole;
  const auto of = [](const char* text) {
    Fraction f;
    assert(Fraction::read(text, &f));
    return f;
  };
  assert(of("90.5").text() == "181/2" && of("-0.10").text() == "-1/10" && of("1.5e3").text() == "1500/1" && of(".25").text() == "1/4");
  assert(of("0.00000000000000000000000000000000000000005").text() == "1/10000000000000000000000000000000000000000");  // the 41st place, rounded up
  assert(of("0.00000000000000000000000000000000000000004").zero() && of("1e-999999999999").zero() && of("0e999999").zero());
  Fraction none;
  for (const char* bad : {"", "-", ".", "1e", "1x", "1 2", "1e401", "nan", "1.2.3"}) assert(!Fraction::read(bad, &none));
  assert((of("1e40") / of("3e39")).text() == "10/3");
  assert((of("1e-39") - of("1e-39")).text() == "0/1" && (Fraction(1) - Fraction(3)).text() == "-2/1");
  assert((Fraction(Whole(1), Whole(3)) + Fraction(Whole(1), Whole(6))).text() == "1/2" && (of("7") / of("2")).floor().text() == "3/1");
  assert((of("123456789012345678901234567890") * of("987654321098765432109876543210")).text() == "121932631137021795226185032733622923332237463801111263526900/1");
  assert(Whole::common(Whole::power_of_ten(30), Whole::power_of_ten(28) * Whole(7)).text() == Whole::power_of_ten(28).text());
}

static std::string digest(const std::string& tja, const ChartDigestAsk& ask = {}) {
  const ChartDigest d = chart_digest(tja, ask);
  if (!d.ok) printf("refused: %s\n", d.refused.c_str());
  assert(d.ok && d.digest.size() == 67 && d.hash.size() == 67);
  return d.digest;
}

static void test_blocks() {
  const std::string head = "BPM:120\nCOURSE:Oni\nLEVEL:8\n";
  const auto alone = [&](const char* notes) { return digest(head + "#START\n" + notes + "\n#END\n"); };
  const std::string all = head + "#START P2\n2000,\n#END\n#START P1\n1000,\n#END\n#START\n3000,\n#END\n";
  const std::string sides = head + "#START P1\n1000,\n#END\n#START P2\n2000,\n#END\n", first = head + "#START P1\n1000,\n#END\n";
  static const struct { int file, seat, together; const char* plays; } CASES[] = {
      {0, 0, 0, "3000,"}, {0, 1, 0, "3000,"}, {0, 0, 1, "1000,"}, {0, 1, 1, "2000,"}, {1, 0, 0, "1000,"}, {1, 1, 0, "2000,"}, {2, 1, 0, "1000,"}, {2, 1, 1, "1000,"}};
  for (const auto& c : CASES) {
    ChartDigestAsk ask;
    ask.seat = c.seat;
    ask.together = c.together;
    assert(digest(c.file == 0 ? all : c.file == 1 ? sides : first, ask) == alone(c.plays));
  }
  // A block asked for by its side has no other in its place.
  for (int side = 0; side < 3; ++side) {
    ChartDigestAsk ask;
    ask.side = side;
    assert(digest(all, ask) == alone(side == 0 ? "3000," : side == 1 ? "1000," : "2000,"));
    assert(chart_digest(first, ask).ok == (side == 1) && chart_digest(sides, ask).ok == (side > 0));
  }
  ChartDigestAsk easy;
  easy.course = 0;
  assert(!chart_digest(all, easy).ok && chart_digest(all, easy).refused == "no such block");
}

static void test_options() {
  const std::string tja = "BPM:120\nOFFSET:-1.25\nCOURSE:Oni\nLEVEL:8\nBALLOON:5\n#START\n12340500,\n#SCROLL 1.5\n80700080,\n#END\n";
  const std::string plain = digest(tja);
  ChartDigestAsk ask;
  ask.speed = 20;
  const std::string fast = digest(tja, ask);
  ask = {};
  ask.inverse = true;
  const std::string inverse = digest(tja, ask);
  ask = {};
  ask.display = true;
  const std::string hidden = digest(tja, ask);
  ask = {};
  ask.flipped = {0, 1, 2, 3, 4, 5, 99};  // rolls and balloons have no other side
  assert(digest(tja, ask) == inverse);
  ask.inverse = true;
  assert(digest(tja, ask) == plain);
  assert(plain != fast && plain != inverse && plain != hidden && fast != inverse && fast != hidden && inverse != hidden);
  ask = {};
  const double other = -1.5, same = -1.25;
  ask.offset_sec = &other;
  assert(digest(tja, ask) != plain);
  ask.offset_sec = &same;
  assert(digest(tja, ask) == plain);
  // An online chart's course and level are the server's (PlayableTja.cs), however the file writes them.
  std::string ura = tja, edit = tja;
  ura.replace(ura.find("COURSE:Oni"), 10, "COURSE:ura");
  edit.replace(edit.find("COURSE:Oni"), 10, "COURSE:Edit");
  const int nine_stars = 9;
  ask.course = 4;
  assert(digest(ura, ask) == digest(edit, ask));
  ask.level = &nine_stars;
  assert(digest(ura, ask) == digest(edit.replace(edit.find("LEVEL:8"), 7, "LEVEL:9"), {4}));
  ask = {4};
  assert(digest(ura, ask) != digest(edit, ask));
  // The level and the course are not in the hash, but in the digest.
  std::string nine = tja;
  nine.replace(nine.find("LEVEL:8"), 7, "LEVEL:9");
  assert(digest(nine) != plain && chart_digest(nine, {}).hash == chart_digest(tja, {}).hash);
}

// The long notes' exact lengths in microseconds: ScoreDurationTests.cs.
static void test_lengths() {
  const std::string zeros(40, '0'), many(10000, '0');
  const struct { std::string bpm, body, lengths; } CASES[] = {
      {"180", "5000,\n0080,", "d 1999998/1\n"},
      {"120", "508,", "d 1375000/1\n"},
      {"120", "58" + std::string(94, '0') + ",\n58" + std::string(94, '0') + ",", "d 125000/3\nd 125000/3\n"},
      {"120", "#DELAY 10\n50\n#BPMCHANGE 240\n#DELAY .25\n08,\n#DELAY 10", "d 1500000/1\n"},
      {"120", "#MEASURE 1/3\n5008,", "d 500000/1\n"},
      {"120", "5000,\n,\n0080,", "d 5000000/1\n"},
      {"120", "5008", "d 1500000/1\n"},
      {"120", "5\n#MEASURE 3/4\n008,", "d 1250000/1\n"},
      {"120", "50\n#DELAY -.25\n08,", "d 1250000/1\n"},
      {"120", "50\n#DELAY -3\n08,", "d -1500000/1\n"},
      {"120", "5000,", "d 2000000/1\n"},
      {"120", "5001,", "d 1500000/1\n"},
      {"512.000000000000000000000000000001", "5800,", "d 117187/1\n"},
      {"512", "5800,", "d 117188/1\n"},
      {"512." + zeros + "1", "5800,", "d 117188/1\n"},
      {"120", "#BPMCHANGE 512.000000000000000000000000000001\n5800,", "d 117187/1\n"},
      {"120", "5\n#DELAY 1.000000000000000000000000000001\n800,", "d 1500000000000000000000000000001/1000000000000000000000000\n"},
      {"120", "5\n#DELAY 0.5" + many + "1\n800,", "d 1000000/1\n"},
      {"120", "5\n#DELAY 0." + zeros.substr(1) + "5\n800,", "d 1000000000000000000000000000000000000001/2000000000000000000000000000000000\n"},
      {"120", "5\n#DELAY 1e-99999999999\n800,", "d 500000/1\n"},
      {"120", "#MEASURE 4." + std::string(9990, '0') + "1/4\n5" + std::string(19999, '0') + ",\n8,", "d 2000000/1\n"},
      {"120", "5008,\n#BRANCHSTART p,50,80\n#N\n#BPMCHANGE 240\n5008,\n#E\n5008,\n#M\n#MEASURE 3/4\n5008,\n#BRANCHEND\n5008,",
       "d 1500000/1\nd 750000/1\nd 1500000/1\nd 1125000/1\nd 1125000/1\n"},
      {"120", "5000,\n#BRANCHSTART p,50,80\n#N\n0000,\n#E\n0000,\n#M\n0000,\n#BRANCHEND\n0080,", "d 5000000/1\n"},
      {"+120.0", "5800,", "d 500000/1\n"},
  };
  for (const auto& c : CASES) {
    std::string text;
    const ChartDigest d = chart_digest("BPM:" + c.bpm + "\nCOURSE:Oni\nLEVEL:7\n#START\n" + c.body + "\n#END\n", {}, &text);
    const std::string want = "course Oni 7\n" + c.lengths;
    if (!d.ok || text.substr(text.rfind("course ")) != want)
      printf("%.60s: %s%.300s, not %s", c.body.c_str(), d.refused.c_str(), d.ok ? text.substr(text.rfind("course ")).c_str() : "\n", want.c_str());
    assert(d.ok && text.substr(text.rfind("course ")) == want);
  }
}

static void test_refused() {
  static const char* const BODIES[] = {"10X0,", "1[5]0,", "7[0]8,", "7[5", "[5]1,", "#BPMCHANGE x\n1,", "#MEASURE 4\n1,", "#N\n1,", "#BRANCHEND\n1,",
                                       "#BRANCHSTART p,1,2\n#N\n1,\n#N\n1,", "5,\n#BRANCHSTART p,1,2\n#N\n8,\n#E\n8,", "11\n#BRANCHSTART p,1,2\n#N\n1,"};
  for (const char* body : BODIES) {
    const ChartDigest d = chart_digest(std::string("BPM:120\nCOURSE:Oni\n#START\n") + body + "\n#END\n", {});
    assert(!d.ok && !d.refused.empty());
  }
  assert(!chart_digest("BPM:0\nCOURSE:Oni\n#START\n1,\n#END\n", {}).ok && !chart_digest("OFFSET:x\nCOURSE:Oni\n#START\n1,\n#END\n", {}).ok);
  assert(!chart_digest("", {}).ok);
}

// KnownVectorTests.cs, OneMeasureOfDonKa. Its other charts are asked for by tja_upstream.py.
static void test_pinned() {
  assert(chart_digest("BPM:120\nCOURSE:Oni\n#START\n1020,\n#END\n", {}).hash == "v2:4bf447484f50655462293e106f2c034aa036bb51c3a01dd1bcc53c4c64fcfd7f");
}

int main(int argc, char** argv) {
  if (argc > 1 && !strcmp(argv[1], "--ask")) return answer();
  test_numbers();
  test_fractions();
  test_pinned();
  test_blocks();
  test_options();
  test_lengths();
  test_refused();
  printf("ok chart digest\n");
  return 0;
}
