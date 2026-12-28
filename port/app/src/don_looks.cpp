#include "don_looks.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "threads_vita.h"

namespace {

std::mutex g_lock;  // over the file

int whole(const Json& v) { return v.is_number() && std::fabs(v.number) < 1e9 ? (int)v.number : 0; }

bool color(const Json& v, unsigned char out[3]) {
  const std::string& s = v.text;
  if (v.type != Json::STRING || s.size() != 7 || s[0] != '#' || s.find_first_not_of("0123456789abcdefABCDEF", 1) != std::string::npos) return false;
  for (size_t c = 0; c < 3; ++c) out[c] = (unsigned char)std::stoi(s.substr(1 + 2 * c, 2), nullptr, 16);
  return true;
}

std::string read(const std::string& path) {
  std::string out;
  if (FILE* f = fopen(path.c_str(), "rb")) {
    char buffer[4096];
    for (size_t n; (n = fread(buffer, 1, sizeof buffer, f)) > 0 && out.size() < (1u << 20);) out.append(buffer, n);
    fclose(f);
  }
  return out;
}

Json state(const std::string& path) {
  Json all;
  // A cut between `remove` and `rename` below leaves the new one behind.
  if (!json_parse(read(path), &all) && !json_parse(read(path + ".tmp"), &all)) return Json();
  return all.type == Json::OBJECT ? all : Json();
}

}  // namespace

DonLook don_look_from(const Json& look) {
  DonLook out = DON_LOOK_DEFAULT;
  if (look.type != Json::OBJECT) return out;
  out.costume = look["costume"].type != Json::BOOL || look["costume"].number != 0;
  out.cos = whole(look["cos"]);
  out.head = whole(look["head"]);
  out.body = whole(look["body"]);
  out.puchi = whole(look["puchi"]);
  out.paint = whole(look["paint"]);
  out.background = whole(look["background"]);
  const std::vector<Json>& colors = look["colors"].items;
  unsigned char parsed[3][3];
  if (colors.size() == 3 && color(colors[0], parsed[0]) && color(colors[1], parsed[1]) && color(colors[2], parsed[2]))
    memcpy(out.color, parsed, sizeof parsed);
  return out;
}

std::vector<DonFile> don_look_files(const Json& answer) {
  std::vector<DonFile> out;
  for (const Json& f : answer["files"].items) {
    DonFile file;
    file.kind = f["kind"].text;
    file.id = whole(f["id"]);
    file.json = &f;
    out.push_back(file);
  }
  return out;
}

bool don_look_dress(const Json& answer, const std::function<std::string(const Json& file)>& path_of, DonDress* out) {
  memset(out, 0, sizeof *out);
  out->look = don_look_from(answer["look"]);
  for (const DonFile& file : don_look_files(answer)) {
    const std::string path = path_of(*file.json);
    if (path.empty()) return false;
    for (int i = 0; i < DON_FILES; ++i) {
      int id = 0;
      const char* kind = don_look_kind(&out->look, i, &id);
      if (don_look_needs(&out->look, i) && id == file.id && file.kind == kind && path.size() < sizeof out->path[i]) memcpy(out->path[i], path.c_str(), path.size() + 1);
    }
  }
  return true;
}

void don_looks_prepare(void) { sync_make(g_lock.native_handle(), nullptr); }

bool don_looks_remember(const std::string& path, const std::string& account, const Json& answer) {
  std::lock_guard<std::mutex> lock(g_lock);
  Json all = state(path);
  all.type = Json::OBJECT;
  Json* at = nullptr;
  for (auto& field : all.fields)
    if (field.first == account) at = &field.second;
  if (!at) {
    all.fields.emplace_back(account, Json());
    at = &all.fields.back().second;
  }
  *at = answer;
  const std::string text = json_text(all), next = path + ".tmp";
  FILE* f = fopen(next.c_str(), "wb");
  if (!f) return false;
  const bool written = fwrite(text.data(), 1, text.size(), f) == text.size();
  if ((fclose(f) != 0) | !written) return false;
  remove(path.c_str());  // the Vita's rename does not replace
  return rename(next.c_str(), path.c_str()) == 0;
}

Json don_looks_recall(const std::string& path, const std::string& account) {
  std::lock_guard<std::mutex> lock(g_lock);
  return state(path)[account.c_str()];
}
