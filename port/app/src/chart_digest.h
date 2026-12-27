// What both consoles of a remote game must agree on for a seat's chart before it starts, and the text it is made of
// (upstream's ChartDigest.cs, and ChartCanonical.cs and ChartHash.cs of TJAParser v0.24.0): the chart as the port's
// own parser reads it and as it will be judged. Where that parser reads a file unlike upstream's, the digests differ,
// as they should. It reads the file again and is for a thread of its own; nothing is kept.
#ifndef OTPV_CHART_DIGEST_H
#define OTPV_CHART_DIGEST_H

#include <string>
#include <vector>

struct ChartDigestAsk {
  int course = 3;            // 0 Easy, 1 Normal, 2 Hard, 3 Oni, 4 Edit
  int seat = 0;              // 0: 1P, 1: 2P
  bool together = false;     // two play, so that a seat's own block goes first (SeatBlocks.cs)
  int side = -1;             // instead of the seat's choice, that block: 0 single, 1 P1, 2 P2, as a remote seat's setup names it
  // PlayOptions, as ChartModifiers.Apply takes them.
  int speed = 10;            // in tenths
  bool inverse = false, display = false;  // あべこべ, ドロン
  std::vector<int> flipped;  // the notes ランダム turned over, by Note.number
  const double* offset_sec = nullptr;     // an online chart's, which the server lists and the file does not decide
  const int* level = nullptr;             // likewise
};

struct ChartDigest {
  bool ok = false;
  std::string digest;     // "d1:" and SHA-256
  std::string hash;       // "v2:" and SHA-256, the chartHash of the servers when no option is on
  std::string refused;    // without `ok`: why
};

ChartDigest chart_digest(const std::string& tja, const ChartDigestAsk& ask);
// The same, with what is hashed given to `text` too.
ChartDigest chart_digest(const std::string& tja, const ChartDigestAsk& ask, std::string* text);

std::string chart_number(double v);  // ChartCanonical.N: the shortest decimal that reads back to the same

#endif  // OTPV_CHART_DIGEST_H
