#include "stage_catalog.h"

#include <strings.h>

#include <algorithm>
#include <cmath>

#include "json.h"
#include "net.h"

namespace stage {

const char* const PART_NAMES[PARTS + 1] = {"header", "scene", "clear", "dancers", "footer", "crowd", "renda", "chibi"};

std::string trimmed(const std::string& text) {
  const auto from = text.find_first_not_of(" \t\r\n\v\f");
  return from == std::string::npos ? "" : text.substr(from, text.find_last_not_of(" \t\r\n\v\f") - from + 1);
}

namespace {

constexpr int VERSION = 1;

// What Newtonsoft reads and json_parse does not: comments, a comma after the last entry, a mark before the first.
std::string plain(const std::string& text) {
  std::string out;
  out.reserve(text.size());
  size_t i = text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
  while (i < text.size()) {
    const char c = text[i];
    if (c == '"') {
      const size_t from = i++;
      while (i < text.size() && text[i] != '"') i += text[i] == '\\' ? 2 : 1;
      i = std::min(i + 1, text.size());
      out.append(text, from, i - from);
    } else if (c == '/' && i + 1 < text.size() && text[i + 1] == '/') {
      while (i < text.size() && text[i] != '\n') ++i;
    } else if (c == '/' && i + 1 < text.size() && text[i + 1] == '*') {
      const size_t end = text.find("*/", i + 2);
      i = end == std::string::npos ? text.size() : end + 2;
      out += ' ';
    } else {
      if (c == '}' || c == ']') {
        const auto last = out.find_last_not_of(" \t\r\n");
        if (last != std::string::npos && out[last] == ',') out[last] = ' ';
      }
      out += c;
      ++i;
    }
  }
  return out;
}

bool whole(const Json& value) { return value.is_number() && std::fabs(value.number) < 2e9 && value.number == std::floor(value.number); }

const Json* object_of(const Json& from, const char* key, const std::string& where) {
  const Json& value = from[key];
  if (value.type == Json::NONE) return nullptr;
  if (value.type != Json::OBJECT) throw Wrong(where + " must be { ... }");
  return &value;
}

void check_entry(const std::string& name, const Json& value, const std::string& where) {
  if (trimmed(name).empty()) throw Wrong(where + " has an entry without a name");
  if (value.type != Json::OBJECT) throw Wrong(where + "." + name + " must be { ... } ({} when it has nothing to say)");
}

bool flag(const Json& from, const char* key, bool otherwise, const std::string& where) {
  const Json& value = from[key];
  if (value.type == Json::NONE) return otherwise;
  if (value.type != Json::BOOL) throw Wrong(where + "." + key + " must be true or false");
  return value.number != 0;
}

int number(const Json& from, const char* key, int otherwise, const std::string& where) {
  const Json& value = from[key];
  if (value.type == Json::NONE) return otherwise;
  if (!whole(value)) throw Wrong(where + "." + key + " must be a whole number");
  return static_cast<int>(value.number);
}

std::string word(const Json& from, const char* key, const std::string& where) {
  const Json& value = from[key];
  if (value.type == Json::NONE) return "";
  if (value.type != Json::STRING) throw Wrong(where + "." + key + " must be a name in quotes");
  return trimmed(value.text);
}

std::string listed(const std::vector<std::string>& names) {
  std::string out;
  for (const auto& name : names) out += (out.empty() ? "" : ", ") + name;
  return out;
}

void unknown(const Json& entry, const std::string& where, const Catalog::Say& warn, const std::vector<std::string>& known) {
  for (const auto& [key, value] : entry.fields)
    if (warn && std::find(known.begin(), known.end(), key) == known.end()) warn(where + "." + key + " is not known here (known: " + listed(known) + ")");
}

Set set_of(const std::string& name, const Json& entry, Part part, std::string where, const Catalog::Say& warn) {
  check_entry(name, entry, where);
  where += "." + name;
  Set set;
  set.name = trimmed(name);
  std::vector<std::string> known{"random"};
  if (part == HEADER) known = {"random", "syncClear"};
  if (part == RENDA) known = {"random", "spread"};
  if (part == DANCERS) known = {"random", "members", "dance", "leave", "leaveEach", "leadFirst", "movie"};
  unknown(entry, where, warn, known);
  set.pooled = flag(entry, "random", true, where);
  if (part == HEADER) set.sync_clear = flag(entry, "syncClear", false, where);
  if (part == RENDA && entry["spread"].type != Json::NONE) {
    if (entry["spread"].type != Json::ARRAY) throw Wrong(where + ".spread must be [[x, y], ...]");
    for (const Json& pair : entry["spread"].items) {
      if (pair.type != Json::ARRAY || pair.items.size() != 2 || !pair.items[0].is_number() || !pair.items[1].is_number())
        throw Wrong(where + ".spread must be [[x, y], ...], each of two numbers");
      set.spread.emplace_back(static_cast<float>(pair.items[0].number), static_cast<float>(pair.items[1].number));
    }
  }
  if (part == DANCERS) {
    set.movie = flag(entry, "movie", false, where);
    set.lead_first = flag(entry, "leadFirst", false, where);
    set.members = number(entry, "members", set.members, where);
    set.dance = number(entry, "dance", set.dance, where);
    set.leave = number(entry, "leave", set.leave, where);
    if (set.members < 1 || set.members > 5) throw Wrong(where + ".members must be 1 to 5");
    if (set.dance < 0 || set.leave <= set.dance) throw Wrong(where + ": leave must come after dance, and neither before 0");
    const Json& each = entry["leaveEach"];
    if (each.type != Json::NONE) {
      if (each.type != Json::ARRAY || !std::all_of(each.items.begin(), each.items.end(), whole)) throw Wrong(where + ".leaveEach must be [frame, ...], whole numbers");
      for (const Json& frame : each.items) set.leave_each.push_back(static_cast<int>(frame.number));
    }
  }
  return set;
}

Pack pack_of(const std::string& name, const Json& entry, const Catalog::Say& warn) {
  check_entry(name, entry, "presets");
  const std::string where = "presets." + name;
  std::vector<std::string> known(PART_NAMES, PART_NAMES + PARTS + 1);
  known.push_back("soloOnly");
  unknown(entry, where, warn, known);
  Pack pack;
  pack.preset = trimmed(name);
  pack.single_only = flag(entry, "soloOnly", false, where);
  pack.chibi = word(entry, "chibi", where);
  for (int part = 0; part < PARTS; ++part) pack.parts[part] = word(entry, PART_NAMES[part], where);
  return pack;
}

bool same_preset(const std::string& a, const std::string& b) { return !strcasecmp(trimmed(a).c_str(), trimmed(b).c_str()); }

}  // namespace

Catalog Catalog::read(const std::string& text, const Say& warn) {
  Json root;
  if (!json_parse(plain(text), &root) || root.type != Json::OBJECT) throw Wrong("it is not JSON");
  const Json& version = root["version"];
  if (!whole(version)) throw Wrong("\"version\" is missing; this game writes " + std::to_string(VERSION));
  if (version.number < 1 || version.number > VERSION)
    throw Wrong("\"version\" is " + std::to_string(static_cast<int>(version.number)) + "; this game reads up to " + std::to_string(VERSION));
  for (const auto& [key, value] : root.fields)
    if (warn && key != "version" && key != "presets" && key != "sets") warn("\"" + key + "\" is not something a catalog has");

  Catalog catalog;
  if (const Json* sets = object_of(root, "sets", "sets")) {
    const std::vector<std::string> parts(PART_NAMES, PART_NAMES + PARTS);
    for (const auto& [key, value] : sets->fields)
      if (warn && std::find(parts.begin(), parts.end(), key) == parts.end()) warn("sets." + key + " is not a part (the parts are " + listed(parts) + ")");
    for (int part = 0; part < PARTS; ++part) {
      const std::string where = "sets." + parts[part];
      if (const Json* entries = object_of(*sets, PART_NAMES[part], where))
        for (const auto& [name, entry] : entries->fields) catalog.sets[part].push_back(set_of(name, entry, static_cast<Part>(part), where, warn));
    }
  }
  if (const Json* presets = object_of(root, "presets", "presets"))
    for (const auto& [name, entry] : presets->fields) catalog.packs.push_back(pack_of(name, entry, warn));
  return catalog;
}

void Catalog::merge(const Catalog& over) {
  for (int part = 0; part < PARTS; ++part)
    for (const Set& set : over.sets[part]) {
      auto at = std::find_if(sets[part].begin(), sets[part].end(), [&](const Set& s) { return s.name == set.name; });
      if (at != sets[part].end()) *at = set;
      else sets[part].push_back(set);
    }
  for (const Pack& pack : over.packs) {
    auto at = std::find_if(packs.begin(), packs.end(), [&](const Pack& p) { return same_preset(p.preset, pack.preset); });
    if (at != packs.end()) *at = pack;
    else packs.push_back(pack);
  }
}

const Pack* Catalog::pack(const std::string& preset) const {
  if (trimmed(preset).empty()) return nullptr;
  for (const Pack& pack : packs)
    if (same_preset(pack.preset, preset)) return &pack;
  return nullptr;
}

const Set* Catalog::set(Part part, const std::string& name) const {
  if (part < PARTS)
    for (const Set& set : sets[part])
      if (set.name == name) return &set;
  return nullptr;
}

const Pack* Catalog::asked(const std::vector<std::string>& presets, Mode mode) const {
  for (const auto& preset : presets)
    if (const Pack* found = pack(preset); found && !(mode == Mode::DOUBLE && found->single_only)) return found;
  return nullptr;
}

Choice Catalog::choose(const std::vector<std::string>& presets, Mode mode, const Random& random, const Has& has, const Catalog* drawn) const {
  const Pack* from = mode == Mode::DAN ? pack("DAN") : mode == Mode::PRACTICE ? pack("PRACTICE") : nullptr;
  if (!from && mode != Mode::DAN) from = asked(presets, mode);
  // StageCatalog.Pick
  const auto pick = [&](Part part) -> std::string {
    const std::string wanted = from ? from->parts[part] : "";
    if (wanted == "-") return part == CLEAR ? "-" : "";
    if (!wanted.empty()) {
      if (set(part, wanted)) return wanted;
      net_log(("stage: the catalog has no set named '" + wanted + "'; one is drawn at random instead").c_str());
    }
    std::vector<const Set*> pool;
    for (const Set& s : (drawn ? drawn : this)->sets[part])
      if (s.pooled && (!has || has(part, s.name))) pool.push_back(&s);
    return pool.empty() ? "" : pool[random(static_cast<unsigned>(pool.size()))]->name;
  };
  Choice choice;
  if (from) choice.preset = from->preset;
  choice.two = mode == Mode::DOUBLE;
  for (Part part : {HEADER, RENDA, SCENE, CLEAR, DANCERS, FOOTER, CROWD})
    if (part == HEADER || part == RENDA || !choice.two) choice.parts[part] = pick(part);
  return choice;
}

std::vector<std::pair<Part, std::string>> Catalog::files(const Choice& choice) const {
  std::vector<std::pair<Part, std::string>> out;
  for (Part part : {HEADER, RENDA, SCENE, CLEAR, DANCERS, FOOTER, CROWD}) {
    const std::string& name = choice.parts[part];
    if (name.empty() || name == "-") continue;
    if (part != DANCERS) {
      out.emplace_back(part, name);
      if (part == HEADER && choice.two) out.emplace_back(part, name + "_2p");
    } else if (const Set* troupe = set(DANCERS, name)) {
      if (troupe->movie) out.emplace_back(part, name);
      else
        for (int i = 0; i < troupe->members; ++i) out.emplace_back(part, name + "_" + std::to_string(i));
    }
  }
  const Pack* from = pack(choice.preset);
  if (from && !from->chibi.empty()) out.emplace_back(CHIBI, from->chibi);
  return out;
}

std::string Catalog::main_file(Part part, const std::string& name) const {
  const Set* troupe = part == DANCERS ? set(part, name) : nullptr;
  return troupe && !troupe->movie ? name + "_0" : name;
}

std::vector<std::pair<Part, std::string>> Catalog::all() const {
  std::vector<std::pair<Part, std::string>> out;
  for (int part = 0; part < PARTS; ++part)
    for (const Set& set : sets[part]) out.emplace_back(static_cast<Part>(part), set.name);
  for (const Pack& pack : packs)
    if (!pack.chibi.empty()) out.emplace_back(CHIBI, pack.chibi);
  return out;
}

}  // namespace stage
