#include "plate_set.h"

#include <cstring>

namespace {

const int DAN_FIRST = 6, DAN_COUNT = 25;  // PlayerInfo
const char* const DEFAULT_TITLE = "Donder Debut!";

bool is_hash(const std::string& s) { return s.size() == 64 && s.find_first_not_of("0123456789abcdef") == std::string::npos; }

bool is_name(const std::string& s) {
  if (s.empty() || s.size() > 64 || s.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_.-") != std::string::npos) return false;
  return s[0] != '_' && s[0] != '.' && s[0] != '-';
}

bool is_item(const std::string& id, const char* folder = nullptr) {
  const size_t cut = id.find('/');
  if (cut == std::string::npos || !is_name(id.substr(cut + 1))) return false;
  const std::string in = id.substr(0, cut);
  return folder ? in == folder : in == "band" || in == "effect" || in == "icon" || in == "composition";
}

template <size_t N>
void put(char (&out)[N], const std::string& text) {
  size_t n = text.size() < N - 1 ? text.size() : N - 1;
  while (n < text.size() && n > 0 && ((unsigned char)text[n] & 0xC0) == 0x80) --n;
  memcpy(out, text.data(), n);
  out[n] = 0;
}

uint32_t color_of(const Json& rgba) {
  uint32_t c = 0;
  for (size_t i = 0; i < 4; ++i) {
    const double v = i < rgba.items.size() ? rgba.items[i].number : 1;
    c |= (uint32_t)((v < 0 ? 0 : v > 1 ? 1 : v) * 255 + 0.5) << (8 * i);
  }
  return c;
}

}  // namespace

bool PlateSet::read(const Json& set, const Json& items) {
  PlateSet next;
  if (set["version"].number != 1 || set["layout"]["states"].type != Json::OBJECT || set["files"].type != Json::OBJECT ||
      items["presets"].type != Json::ARRAY) return false;
  next.states = set["layout"]["states"];
  for (const auto& file : set["files"].fields) {
    if (!is_item(file.first) || !is_hash(file.second.text)) return false;
    next.files[file.first] = file.second.text;
  }
  for (const Json& preset : items["presets"].items) {
    if (preset["kind"].text != "player") continue;  // the others are the computer's
    const Json& layers = preset["layers"];
    Title title;
    title.band = layers["band"].text;
    title.effect = layers["effect"].text;
    title.icon = layers["icon"].text;
    title.over = !title.effect.empty() && layers["effectOverflow"].number != 0;
    if (!is_name(preset["name"].text) || !is_item(title.band, "band") || (!title.effect.empty() && !is_item(title.effect, "effect")) ||
        (!title.icon.empty() && !is_item(title.icon, "icon"))) return false;
    next.titles[preset["name"].text] = title;
  }
  if (!next.titles.count("wood")) return false;
  std::swap(*this, next);
  return true;
}

void plate_compose(const PlateSet& set, const Json& profile, int side, OnlinePlate* out) {
  memset(out, 0, sizeof *out);
  out->side = side;
  auto file = [&](const std::string& id) {
    const auto found = set.files.find(id);
    return found == set.files.end() ? std::string() : found->second;
  };

  // ProfileNameplate.From
  const Json& title = profile["title"];
  std::string name = title["nameTranslations"][lang_now() == LANG_ZH ? "zh-Hans" : lang_code()].text;
  if (name.empty()) name = title["name"].text;
  const bool has_title = !name.empty() && name != DEFAULT_TITLE;
  const Json& dan = profile["dan"];
  const int rank = dan["index"].is_number() ? (int)dan["index"].number : -1, verdict = (int)dan["verdict"].number;
  const bool has_dan = rank >= DAN_FIRST && rank < DAN_COUNT;
  if (has_title) put(out->title, name);

  // StateFor
  const std::string player = side ? "2p" : "1p";
  const std::string state = !has_title && !has_dan ? player + "_coin" : player + (has_title ? "_shougou" : "") + (has_dan ? "_dani" : "");
  for (const Json& row : set.states[state.c_str()].items) {
    const std::string& role = row["role"].text;
    if (out->row_count == ONLINE_PLATE_ROWS) break;
    OnlinePlateRow* to = &out->rows[out->row_count];
    if (role == "base") to->role = ONLINE_PLATE_BASE;
    else if (role == "title_instance") to->role = ONLINE_PLATE_BAND;
    else if (role == "plate_player_no") to->role = ONLINE_PLATE_BADGE;
    else if (role == "dani") to->role = ONLINE_PLATE_DAN;
    else if (role == "text_title") to->role = ONLINE_PLATE_TITLE;
    else if (role == "text_name") to->role = ONLINE_PLATE_NAME;
    else if (role == "blank_instance") to->role = ONLINE_PLATE_BLANK;
    else if (role == "rankup_instance") to->role = ONLINE_PLATE_RANKUP;
    else continue;
    put(to->clip, to->role == ONLINE_PLATE_BLANK ? "off" : row["clip"].text);  // PlayerInfo.plateBlank
    to->x = (float)row["x"].number;
    to->y = (float)row["y"].number;
    to->width = (float)row["width"].number;
    to->size = (float)row["size"].number;
    to->stroke = (float)row["stroke"].number;
    to->color = color_of(row["rgba"]);
    ++out->row_count;
  }
  put(out->files[ONLINE_PLATE_PLATES], file("composition/plates"));
  put(out->files[ONLINE_PLATE_BADGES], file("composition/badges"));
  put(out->files[ONLINE_PLATE_BLANKS], file("composition/blank"));
  if (has_dan) {
    const bool gold = verdict >= 4 || dan["gold"].number != 0;
    const int combo = verdict >= 1 && verdict <= 6 ? (verdict - 1) % 3 : 0, level = rank - DAN_FIRST;
    put(out->files[ONLINE_PLATE_EMBLEM], file(combo == 2 ? "composition/dan-donfull" : combo == 1 ? "composition/dan-full" : "composition/dan-clear"));
    put(out->dan_clip, (level < 5 ? std::to_string(5 - level) + "kyuu" : std::to_string(level - 4) + "dan") + (gold ? "_gold" : "_red"));
  }
  if (!has_title) return;

  // Worn: the title's own layers where the site gave them, else those of its style.
  const auto style = set.titles.find(title["style"].text);
  PlateSet::Title worn = style == set.titles.end() ? set.titles.at("wood") : style->second;
  std::string hashes[3];
  const Json& layers = title["layers"];
  if (is_item(layers["band"].text, "band")) {
    worn.band = layers["band"].text;
    worn.effect = is_item(layers["effect"].text, "effect") ? layers["effect"].text : "";
    worn.icon = is_item(layers["icon"].text, "icon") ? layers["icon"].text : "";
    worn.over = !worn.effect.empty() && layers["effectOverflow"].number != 0;
    static const char* const SLOTS[3] = {"band", "effect", "icon"};
    for (int i = 0; i < 3; ++i)
      if (is_hash(layers["hashes"][SLOTS[i]].text)) hashes[i] = layers["hashes"][SLOTS[i]].text;
  }
  const std::string* const ids[3] = {&worn.band, &worn.effect, &worn.icon};
  for (int i = 0; i < 3; ++i)
    if (!ids[i]->empty()) put(out->files[ONLINE_PLATE_BAND_FILE + i], hashes[i].empty() ? file(*ids[i]) : hashes[i]);
  // NameplateLayers.Apply: a band that is none of the set's titles', and an effect that stays inside, are cut.
  bool known = false;
  for (const auto& t : set.titles) known = known || t.second.band == worn.band;
  out->cut_band = !known;
  out->cut_effect = !worn.effect.empty() && !worn.over;
  if (out->cut_band || out->cut_effect) put(out->files[ONLINE_PLATE_SHAPE], file("band/lumen-title-wood"));
}
