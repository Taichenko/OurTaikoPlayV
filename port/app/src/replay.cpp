#include "replay.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>

#include "json.h"
#include "version.h"

namespace {

constexpr int MAX_INPUTS = ONLINE_MAX_INPUTS, MAX_FLIPPED = 100000;
constexpr double MAX_TIME_MS = 86400000;
constexpr int MIN_SPEED = 1, MAX_SPEED = 40, DEFAULT_SPEED = 10, LAST_RANDOM = 2;  // PlayOptions, RandomMode.Detarame

struct Freer {
  void operator()(void* p) const { free(p); }
};

// One that grows as the numbers come in and never beyond `most`: a document says nothing of its length before.
template <class T>
struct List {
  std::unique_ptr<T, Freer> items;
  int count = 0, room = 0;
  const int most;
  explicit List(int limit) : most(limit) {}
  bool add(const T& item) {
    if (count == most) return false;
    if (count == room) {
      const int more = std::min(most, room ? room * 2 : 512);
      T* const grown = (T*)realloc(items.get(), sizeof(T) * (size_t)more);
      if (!grown) return false;
      items.release();
      items.reset(grown);
      room = more;
    }
    items.get()[count++] = item;
    return true;
  }
  void clear() { items.reset(); count = room = 0; }
};

// PlayRecord.Int
bool whole(const Json& v, double least, double most, int* out) {
  if (v.type != Json::NUMBER || !v.whole || !(v.number >= least && v.number <= most)) return false;
  *out = (int)v.number;
  return true;
}
bool any_int(const Json& v, int* out) { return whole(v, -2147483648.0, 2147483647.0, out); }

bool valid_time(double ms) { return fabs(ms) <= MAX_TIME_MS; }  // no NaN either

// The items of an array while `good`, which `take` says of each; what comes after a wrong one is passed over.
bool read_list(JsonReader& in, bool* good, const std::function<bool(bool* good)>& take) {
  *good = in.type() == Json::ARRAY;
  if (!*good) return in.value(nullptr);
  return in.array([&] { return *good ? take(good) : in.value(nullptr); });
}

bool read_inputs(JsonReader& in, List<OnlineInput>* out, bool* good) {
  Json pair[2];
  int n = 0;
  const std::function<bool()> half = [&] {
    const bool read = in.scalar(n < 2 ? &pair[n] : nullptr);
    ++n;
    return read;
  };
  out->clear();
  return read_list(in, good, [&](bool* fine) {
    if (in.type() != Json::ARRAY) {
      *fine = false;
      return in.value(nullptr);
    }
    n = 0;
    if (!in.array(half)) return false;
    OnlineInput input;
    *fine = n == 2 && pair[0].type == Json::NUMBER && valid_time(pair[0].number) && whole(pair[1], 0, 3, &input.type);
    if (*fine) {
      input.ms = pair[0].number;
      *fine = out->add(input);
    }
    return true;
  });
}

bool read_flipped(JsonReader& in, List<int>* out, bool* good) {
  Json item;
  double least = 0;
  out->clear();
  return read_list(in, good, [&](bool* fine) {
    if (!in.scalar(&item)) return false;
    int number;
    *fine = whole(item, least, 2147483647.0, &number) && out->add(number);
    if (*fine) least = number + 1.0;
    return true;
  });
}

int swapped(int kind) {
  switch (kind) {
    case OTPV_NOTE_DON: return OTPV_NOTE_KA;
    case OTPV_NOTE_KA: return OTPV_NOTE_DON;
    case OTPV_NOTE_BIG_DON: return OTPV_NOTE_BIG_KA;
    case OTPV_NOTE_BIG_KA: return OTPV_NOTE_BIG_DON;
    default: return kind;
  }
}

}  // namespace

// PlayRecord.FromJson. Its fields may come in any order, and of two with one name the last counts, as upstream's
// reader has it.
bool replay_read(JsonReader& in, Replay** out) {
  *out = nullptr;
  if (in.type() != Json::OBJECT) return in.value(nullptr);
  Json version, audio, visual, speed, inverse, display, random;
  List<OnlineInput> inputs(MAX_INPUTS);
  List<int> flipped(MAX_FLIPPED);
  bool has_inputs = false, has_options = false, has_flipped = false;
  const bool read = in.object([&](const std::string& key) {
    if (key == "version") return in.scalar(&version);
    if (key == "audio_offset_ms") return in.scalar(&audio);
    if (key == "visual_offset_ms") return in.scalar(&visual);
    if (key == "inputs") return read_inputs(in, &inputs, &has_inputs);
    if (key != "options") return in.value(nullptr);
    speed = inverse = display = random = Json();
    has_flipped = false;
    has_options = in.type() == Json::OBJECT;
    if (!has_options) return in.value(nullptr);
    return in.object([&](const std::string& option) {
      if (option == "speed") return in.scalar(&speed);
      if (option == "inverse") return in.scalar(&inverse);
      if (option == "display") return in.scalar(&display);
      if (option == "random") return in.scalar(&random);
      if (option == "flipped") return read_flipped(in, &flipped, &has_flipped);
      return in.value(nullptr);
    });
  });
  if (!read) return false;

  Replay r = {};
  r.speed = DEFAULT_SPEED;
  if (!whole(version, 1, 2, &r.version) || !any_int(audio, &r.audio_offset_ms) || !any_int(visual, &r.visual_offset_ms) || !has_inputs) return true;
  if (r.version == 2) {
    if (!has_options || !whole(speed, MIN_SPEED, MAX_SPEED, &r.speed) || !whole(random, 0, LAST_RANDOM, &r.random) || inverse.type != Json::BOOL ||
        display.type != Json::BOOL || !has_flipped)
      return true;
    r.inverse = inverse.number != 0;
    r.display = display.number != 0;
    r.flipped_count = flipped.count;
  }
  Replay* const made = (Replay*)malloc(sizeof r);
  if (!made) return true;
  r.input_count = inputs.count;
  r.inputs = inputs.items.release();
  if (r.version == 2) r.flipped = flipped.items.release();
  *made = r;
  *out = made;
  return true;
}

// PlayRecord.ToJson. `client`: the replay says what it was played on, which upstream's does not.
std::string replay_text(const OnlinePlay& play, bool client) {
  bool recorded = play.inputs && play.input_count <= MAX_INPUTS && play.flipped_count <= MAX_FLIPPED;
  for (int i = 0; recorded && i < play.input_count; ++i) recorded = valid_time(play.inputs[i].ms);
  if (!recorded) return "null";
  std::string out = "{\"version\":2,\"audio_offset_ms\":" + std::to_string(play.audio_offset_ms) + ",\"visual_offset_ms\":" +
                    std::to_string(play.visual_offset_ms) + ",\"inputs\":[";
  for (int i = 0; i < play.input_count; ++i) {
    char pair[48];
    snprintf(pair, sizeof pair, "%s[%.15g,%d]", i ? "," : "", play.inputs[i].ms, play.inputs[i].type);
    out += pair;
  }
  out += "],\"options\":{\"speed\":" + std::to_string(play.speed) + ",\"inverse\":" + (play.inverse ? "true" : "false") +
         ",\"display\":" + (play.display ? "true" : "false") + ",\"random\":" + std::to_string(play.random) + ",\"flipped\":[";
  for (int i = 0; i < play.flipped_count; ++i) out += (i ? "," : "") + std::to_string(play.flipped[i]);
  out += "]}";
  if (client) out += ",\"client\":{\"platform\":\"PS Vita\",\"version\":\"" OTPV_VERSION "\"}";
  return out + "}";
}

extern "C" {

Replay* replay_parse(const char* json, size_t size) {
  size_t at = 0;
  JsonReader in([&](char* buffer, int room) {
    const size_t n = std::min((size_t)room, size - at);
    memcpy(buffer, json + at, n);
    at += n;
    return (int)n;
  });
  Replay* out;
  return replay_read(in, &out) ? out : nullptr;
}

void replay_free(Replay* replay) {
  if (!replay) return;
  free(replay->inputs);
  free(replay->flipped);
  free(replay);
}

char* replay_write(const OnlinePlay* play, int client) { return strdup(replay_text(*play, client != 0).c_str()); }

void replay_apply(const Replay* replay, OtpvLoadedChart* chart) {
  const int* const end = replay->flipped + replay->flipped_count;
  for (int i = 0; i < chart->note_count; ++i) {
    OtpvNote* n = &chart->notes[i];
    if (!n->plain_kind) n->plain_kind = n->kind;  // nothing has turned it yet
    n->kind = replay->inverse ? swapped(n->plain_kind) : n->plain_kind;
    if (std::binary_search((const int*)replay->flipped, end, n->number)) n->kind = swapped(n->kind);
  }
  songlib_assign_moji(chart);
}

ReplayFeed replay_feed(const Replay* replay, const OtpvLoadedChart* chart) { return {replay, chart->offset_ms, 0}; }

int replay_take(ReplayFeed* feed, double ms, double* at, int* is_ka, int* is_right) {
  if (feed->next >= feed->of->input_count) return 0;
  const OnlineInput* input = &feed->of->inputs[feed->next];
  if (input->ms + feed->offset_ms > ms) return 0;
  ++feed->next;
  *at = input->ms + feed->offset_ms;
  *is_ka = input->type == 0 || input->type == 3;
  *is_right = input->type >= 2;
  return 1;
}

}  // extern "C"
