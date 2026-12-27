// StageCatalog.cs, StageCatalogFile.cs: every backdrop set there is, by part, and how one is put together for a play. A
// chart whose SCENEPRESET (or whose folder's) names a preset gets that, any other each part drawn at random by itself.
#ifndef OTPV_STAGE_CATALOG_H
#define OTPV_STAGE_CATALOG_H

#include <array>
#include <functional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace stage {

// The part folders, in the order a catalog has them; CHIBI has no sets of its own, only presets name one.
enum Part { HEADER, SCENE, CLEAR, DANCERS, FOOTER, CROWD, RENDA, PARTS, CHIBI = PARTS };
extern const char* const PART_NAMES[PARTS + 1];

// StageMode, but for the tutorial, which the console has not. DOUBLE: two lanes, which get a header each and the
// drumroll effect.
enum class Mode { SINGLE, DAN, PRACTICE, DOUBLE };

// StageSet; of dancers StageTroupe.
struct Set {
  std::string name;
  bool pooled = true;      // drawn at random; not a set only a preset uses
  bool sync_clear = false; // a header's clear layers keep in phase with its normal ones
  std::vector<std::pair<float, float>> spread;  // how far each clip of a renda is thrown from its place
  int members = 5, dance = 80, leave = 720;     // rig frames, 40 a beat
  std::vector<int> leave_each;
  bool lead_first = false, movie = false;
  int leave_at(int slot) const { return slot < static_cast<int>(leave_each.size()) ? leave_each[slot] : leave; }
};

// StagePack: of each part a set's name, "-" for none, or "" to be drawn.
struct Pack {
  std::string preset, chibi;
  bool single_only = false;
  std::array<std::string, PARTS> parts;
};

// StageChoice: the sets' names, "" where it has none. CLEAR is "-" where the pack wants no clear scene at all, which
// takes away one the scene has of its own too.
struct Choice {
  std::string preset;
  std::array<std::string, PARTS> parts;
  bool two = false;  // of Mode::DOUBLE
};

struct Wrong : std::runtime_error {
  using std::runtime_error::runtime_error;
};

struct Catalog {
  using Random = std::function<unsigned(unsigned n)>;                    // one of 0 .. n - 1
  using Has = std::function<bool(Part part, const std::string& set)>;    // whether a set's files are here
  using Say = std::function<void(const std::string&)>;

  std::array<std::vector<Set>, PARTS> sets;
  std::vector<Pack> packs;

  // Throws Wrong, saying where, for a text that is not one; `warn` is told what was passed over.
  static Catalog read(const std::string& text, const Say& warn = {});
  // What `over` has takes the place of what has its name here, and the rest comes after.
  void merge(const Catalog& over);

  const Pack* pack(const std::string& preset) const;  // letter case and outer spaces aside
  const Set* set(Part part, const std::string& name) const;
  // The first of the presets that is here: the chart's own comes first, then its folders' from the nearest outwards.
  const Pack* asked(const std::vector<std::string>& presets, Mode mode) const;
  // `pool`: whose sets are drawn, where it is not this one (StageLibrary.PoolOf).
  Choice choose(const std::vector<std::string>& presets, Mode mode, const Random& random, const Has& has = {}, const Catalog* pool = nullptr) const;
  std::vector<std::pair<Part, std::string>> files(const Choice& choice) const;
  // Without which the set cannot be drawn: of a troupe the first dancer's.
  std::string main_file(Part part, const std::string& set) const;
  std::vector<std::pair<Part, std::string>> all() const;
};

std::string trimmed(const std::string& text);

}  // namespace stage

#endif  // OTPV_STAGE_CATALOG_H
