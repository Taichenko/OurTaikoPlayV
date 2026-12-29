#include "don_outfit.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "asset_io.h"
#include "glb.h"
#include "log_vita.h"
#include "pictures.h"
#include "skin.h"

const char* const DON_PUCHI_CLIPS[OTANIM_CLIPS] = {"idle", "gogo", "combo", "fullgauge", "happy", "miss", "clear", "balloon"};

namespace {

const long FILE_MOST = 8L << 20;  // the largest model seen is under 1 MB
const int SHEET_MOST = 2048;      // a side of a picture before it is made smaller
// Of the model target's pixels to a metre (don3d.c DON_SIZE): two of them are one of the screen's.
const float TARGET = 975.0f;
// What an outfit's sheets take of the texture memory at most, with their tints: larger ones are halved until they do.
const unsigned SHEETS_BYTES = 6u << 20;
// And while they are read, of the heap: so many texels, 16 MB. The largest outfit seen has 2.7 million.
const size_t TEXELS_READ = 4u << 20;
// How many texels its triangles are held against in all (alphas): a file may have each of them lie over a whole sheet.
// Of the outfits seen none has more than 200,000.
const long TEXELS_SEEN = 16L << 20;
const float FACE_PLANE = 0.137f, FACE_SCALE = 4.0f / 3.0f;  // DonPart.FacePlaneSize, FacePlateScale

struct Pixels {
  int w = 0, h = 0;
  std::vector<uint32_t> px;
};

bool read_file(const char* path, std::vector<uint8_t>* out) {
  FILE* f = *path ? asset_open(path) : nullptr;
  if (!f) return false;
  fseek(f, 0, SEEK_END);
  const long size = ftell(f);
  fseek(f, 0, SEEK_SET);
  bool ok = size > 0 && size <= FILE_MOST;
  if (ok) {
    out->resize((size_t)size);
    ok = fread(out->data(), 1, out->size(), f) == out->size();
  }
  fclose(f);
  return ok;
}

bool take(uint32_t* px, int w, int h, Pixels* out) {
  if (!px) return false;
  const bool ok = w > 0 && h > 0 && w <= SHEET_MOST && h <= SHEET_MOST;
  if (ok) {
    out->w = w;
    out->h = h;
    out->px.assign(px, px + (size_t)w * (size_t)h);
  }
  free(px);
  return ok;
}

bool decode(const uint8_t* data, size_t size, Pixels* out) {
  int w = 0, h = 0;
  uint32_t* px = pictures_decode_within(data, (int)size, SHEET_MOST, &w, &h);
  return take(px, w, h, out);
}

bool skin_sheet(const char* name, Pixels* out) {
  int w = 0, h = 0;
  uint32_t* px = skin_read(name, &w, &h);
  return take(px, w, h, out);
}

// ---- colours: in linear light, as the project renders (don_bake.py has the same for the plain Don) ----
double linear(double v) {
  v /= 255.0;
  return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4);
}
uint8_t srgb(double v) {
  v = v < 0 ? 0 : v > 1 ? 1 : v;
  v = v <= 0.0031308 ? v * 12.92 : 1.055 * pow(v, 1 / 2.4) - 0.055;
  return (uint8_t)floor(v * 255.0 + 0.5);
}
struct Light {
  float of[256];
  uint8_t back[4097];  // of a light in 1/4096: fine enough but for the darkest, which are taken in full
  Light() {
    for (int i = 0; i < 256; ++i) of[i] = (float)linear(i);
    for (int i = 0; i <= 4096; ++i) back[i] = srgb(i / 4096.0);
  }
  uint8_t value(float v) const { return v < 0.05f ? srgb(v) : back[(int)(std::min(v, 1.0f) * 4096.0f + 0.5f)]; }
};
const Light& light() {
  static const Light table;
  return table;
}

// Chara3D.SetDonColors (YataiDON recolor_texture).
void recolor(Pixels* p, const DonLook& look) {
  for (uint32_t& c : p->px) {
    const int r = (int)(c & 255), g = (int)(c >> 8 & 255), b = (int)(c >> 16 & 255);
    const int most = std::max(r, std::max(g, b)), least = std::min(r, std::min(g, b));
    if ((float)most <= 0.05f * 255 || (float)(most - least) <= 0.08f * 255) continue;
    const unsigned char* to = look.color[b > r && b >= g ? 2 : g > r && g > b ? 1 : 0];
    c = OTPV_RGBA(to[0], to[1], to[2], c >> 24);
  }
}

void multiply(Pixels* p, const float factor[4]) {
  if (factor[0] == 1 && factor[1] == 1 && factor[2] == 1 && factor[3] == 1) return;
  uint8_t to[4][256];
  for (int c = 0; c < 4; ++c) {
    const double by = std::min(1.0f, std::max(0.0f, factor[c]));
    for (int i = 0; i < 256; ++i) to[c][i] = c < 3 ? srgb(linear(i) * linear(by * 255.0)) : (uint8_t)(i * by + 0.5);
  }
  for (uint32_t& c : p->px) c = OTPV_RGBA(to[0][c & 255], to[1][c >> 8 & 255], to[2][c >> 16 & 255], to[3][c >> 24]);
}

// don_bake.py filter_rows: a sheet of a few rows (the drum's body has 8) is read between two of them, which the
// Vita's filter would mix as values: `times` as many, each the source's own sample there.
void more_rows(Pixels* p, int times) {
  Pixels out;
  out.w = p->w;
  out.h = p->h * times;
  out.px.resize((size_t)out.w * (size_t)out.h);
  for (int y = 0; y < out.h; ++y) {
    const double at = (y + 0.5) / times - 0.5;
    const int lo = (int)floor(at);
    const double f = at - lo;
    const uint32_t *a = &p->px[(size_t)((lo + p->h) % p->h * p->w)], *b = &p->px[(size_t)((lo + 1) % p->h * p->w)];
    for (int x = 0; x < out.w; ++x) {
      uint8_t c[3];
      for (int k = 0; k < 3; ++k) c[k] = srgb(linear(a[x] >> 8 * k & 255) * (1 - f) + linear(b[x] >> 8 * k & 255) * f);
      out.px[(size_t)(y * out.w + x)] = OTPV_RGBA(c[0], c[1], c[2], a[x] >> 24);
    }
  }
  *p = std::move(out);
}

// To w x h, not larger: every new texel the mean light of what it covers, by how opaque that is.
void shrink(Pixels* p, int w, int h) {
  if (w == p->w && h == p->h) return;
  const Light& l = light();
  Pixels out;
  out.w = w;
  out.h = h;
  out.px.resize((size_t)w * (size_t)h);
  const float sx = (float)p->w / (float)w, sy = (float)p->h / (float)h;
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const float x0 = (float)x * sx, x1 = x0 + sx, y0 = (float)y * sy, y1 = y0 + sy;
      float sum[4] = {0}, all = 0;
      for (int v = (int)y0; v < p->h && (float)v < y1; ++v)
        for (int u = (int)x0; u < p->w && (float)u < x1; ++u) {
          const float part = (std::min(x1, (float)u + 1) - std::max(x0, (float)u)) * (std::min(y1, (float)v + 1) - std::max(y0, (float)v));
          const uint32_t c = p->px[(size_t)(v * p->w + u)];
          const float a = part * (float)(c >> 24);
          for (int k = 0; k < 3; ++k) sum[k] += a * l.of[c >> 8 * k & 255];
          sum[3] += a;
          all += part;
        }
      uint32_t c = 0;
      if (sum[3] > 0) {
        for (int k = 0; k < 3; ++k) c |= (uint32_t)l.value(sum[k] / sum[3]) << 8 * k;
        c |= (uint32_t)std::min(255.0f, std::max(1.0f, sum[3] / all + 0.5f)) << 24;
      }
      out.px[(size_t)(y * w + x)] = c;
    }
  *p = std::move(out);
}

int power_of_two(int v) {
  int p = 1;
  while (2 * p <= v) p *= 2;
  return p;
}

// What a value becomes under a tint (don3d.c DON_TINT_*; DonComposite.shader's rgb * (1 - amount) + colour).
void tinted(int tint, uint8_t to[3][256]) {
  static const struct { double amount; int add[3]; } TINT[3] = {{0, {0, 0, 0}}, {0.35, {0, 0, 0}}, {0, {125, 110, 5}}};
  for (int c = 0; c < 3; ++c)
    for (int i = 0; i < 256; ++i)
      to[c][i] = tint ? srgb(linear(i) * (1 - TINT[tint].amount) + linear(TINT[tint].add[c])) : (uint8_t)i;
}

// Its three tints, or the first of them alone, as textures where there is room for them now.
bool sheet_of(const Pixels& p, DonSheet* out, int tints = 3) {
  out->w = p.w;
  out->h = p.h;
  uint32_t all = 0xFFFFFFFFu;
  for (uint32_t c : p.px) all &= c;
  out->opaque = all >> 24 == 255;
  for (int t = 0; t < tints; ++t) {
    uint32_t* px = (uint32_t*)malloc(p.px.size() * 4);
    if (!px) return false;
    uint8_t to[3][256];
    tinted(t, to);
    for (size_t i = 0; i < p.px.size(); ++i) {
      const uint32_t c = p.px[i];
      px[i] = OTPV_RGBA(to[0][c & 255], to[1][c >> 8 & 255], to[2][c >> 16 & 255], c >> 24);
    }
    out->tex[t] = gfx_texture_ahead(px, p.w, p.h);
    if (out->tex[t]) free(px);
    else out->px[t] = px;
  }
  return true;
}

// ---- a part ----
struct Material {  // DonPart.MaterialInfo
  int image = -1;
  float color[4] = {1, 1, 1, 1};
  bool recolor = false, face = false, blend = false, two_sided = false;
};

// Which materials there are and how each is drawn (DonPart.ReadMaterials). `mini`: the face is chibidon's.
std::vector<Material> read_materials(const Glb& glb, bool* mini) {
  std::vector<Material> out;
  bool faced = false;
  *mini = false;
  for (const Json& m : glb["materials"].items) {
    Material info;
    const Json& pbr = m["pbrMetallicRoughness"];
    if (pbr["baseColorTexture"].type == Json::OBJECT) info.image = glb_index(glb.item("textures", pbr["baseColorTexture"]["index"])["source"], 1 << 16);
    const std::vector<Json>& f = pbr["baseColorFactor"].items;
    if (f.size() == 4)
      for (size_t c = 0; c < 4; ++c) info.color[c] = (float)f[c].number;
    const std::string& shader = m["extras"]["shaderType"].text;
    if (shader == "taikoEffectChangeColors") info.recolor = true;
    else if (shader == "taikoEffectFace" && !faced) info.face = faced = true;
    std::string name = m["name"].text;
    for (char& c : name) c = (char)tolower((unsigned char)c);
    const auto has = [&](const char* what) { return name.find(what) != std::string::npos; };
    if (!faced && name.compare(0, 15, "body_027000_02_") == 0) {
      info.face = faced = *mini = true;
      info.recolor = false;
    }
    const bool additive = has("_aa_add"), cutout = has("_color_s_cus_") && !has("_a_ab");
    info.blend = !info.face && (has("_a_ab") || (m["alphaMode"].text == "BLEND" && !cutout));
    info.two_sided = has("cullnone");
    if (additive && !info.face) info.color[0] = info.color[1] = info.color[2] = info.color[3] = 1;
    out.push_back(info);
  }
  return out;
}

struct Mid { uint16_t of[2]; };
struct Prim {
  std::vector<DonVertex> v;
  std::vector<Mid> mid;
  std::vector<std::pair<float, float>> uv;  // of `v`, and then of `mid`
  std::vector<std::pair<float, float>> size;  // target pixels: where it is in its bind pose, seen from the front
  std::vector<uint16_t> solid, clear, idx;
  int part = 0, stage = 0, sheet = 0, two_sided = 0;
};

struct Sheet {
  int part = 0, image = -1, face = 0;  // what it is of
  Material material;
  double texels = 0, pixels = 0;  // that its triangles cover, of it and of the target
  Pixels px;
};

class Builder {
 public:
  Builder(DonModel* to, const DonLook& look, const DonBone* bones, int nbones) : m_(to), look_(look), bones_(bones), nbones_(nbones) {}

  // `still`: it is never posed (Chara3D.background). False: it cannot be read, and nothing of it is there.
  bool part(const std::vector<uint8_t>& file, bool normalize_face, bool still);
  // The plain Don's own part in the look's colours, for a file that is not there: its face plate, or all the rest.
  bool stand_in(const DonModel* plain, bool face);
  bool faced() const {
    for (const Prim& p : prims_)
      if (p.stage == DON_FACE) return true;
    return false;
  }
  bool finish(const Pixels& faces, bool still);

 private:
  int joint(int of, const float bind[16], bool still);
  int joint(const DonJoint& j);
  int sheet(const Glb& glb, const Material& m, int part);
  bool primitive(const Glb& glb, const Json& p, const std::vector<int>& joints, int part, Prim* out);
  void split(Prim* p, const Pixels& px);

  size_t mids_ = 0;  // so many more vertices there may be
  long seen_ = TEXELS_SEEN;

  DonModel* m_;
  const DonLook& look_;
  const DonBone* bones_;
  int nbones_;
  std::vector<Prim> prims_;
  std::vector<Sheet> sheets_;
  std::vector<DonJoint> joints_;
};

// The model's joint that moves with the motions' `of` and is bound by the inverse `bind` (column-major), or stays.
int Builder::joint(int of, const float bind[16], bool still) {
  DonJoint j;
  memset(&j, 0, sizeof j);
  j.of = still ? -1 : of;
  if (j.of >= 0) {
    const float* b = bones_[of].bind;
    float off = 0;
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 4; ++c) {
        double v = c == 3 ? b[4 * r + 3] : 0;
        for (int k = 0; k < 3; ++k) v += (double)b[4 * r + k] * bind[4 * c + k];
        j.fix[4 * r + c] = (float)v;
        off = std::max(off, fabsf((float)v - (r == c ? 1.0f : 0.0f)));
      }
    // what the bake's rounding makes of the same matrix
    if (off < 2e-5f) for (int k = 0; k < 12; ++k) j.fix[k] = k % 5 ? 0.0f : 1.0f;
    else j.moved = 1;
  }
  return joint(j);
}

int Builder::joint(const DonJoint& j) {
  for (size_t i = 0; i < joints_.size(); ++i) {
    if (joints_[i].of != j.of) continue;
    float off = 0;
    for (int k = 0; k < 12; ++k) off = std::max(off, fabsf(joints_[i].fix[k] - j.fix[k]));
    if (off < 1e-6f) return (int)i;
  }
  if (joints_.size() == DON_MOST_JOINTS) return -1;
  joints_.push_back(j);
  return (int)joints_.size() - 1;
}

int Builder::sheet(const Glb& glb, const Material& m, int part) {
  for (size_t i = 0; i < sheets_.size(); ++i) {
    const Sheet& s = sheets_[i];
    if (m.face ? s.face : !s.face && s.part == part && s.image == m.image && s.material.recolor == m.recolor && !memcmp(s.material.color, m.color, sizeof m.color))
      return (int)i;
  }
  if (sheets_.size() == DON_MOST_SHEETS) return -1;
  Sheet s;
  s.part = part;
  s.image = m.image;
  s.face = m.face;
  s.material = m;
  const uint8_t* at;
  size_t size;
  if (!m.face) {
    if (m.image < 0 || !glb.image(m.image, &at, &size) || !decode(at, size, &s.px)) {  // the shader's "white"
      s.px.w = s.px.h = 8;
      s.px.px.assign(64, 0xFFFFFFFFu);
    } else if (m.recolor) {
      recolor(&s.px, look_);
    }
    multiply(&s.px, m.color);
    if (s.px.h <= 16 && s.px.w > s.px.h) more_rows(&s.px, 8);
    // One that is no power of two would not repeat (gfx.h).
    int w = power_of_two(s.px.w), h = power_of_two(s.px.h);
    size_t read = 0;
    for (const Sheet& other : sheets_) read += other.px.px.size();
    for (; read + (size_t)w * (size_t)h > TEXELS_READ && std::max(w, h) > 8; h = std::max(1, h / 2)) w = std::max(1, w / 2);
    shrink(&s.px, w, h);
  }
  sheets_.push_back(std::move(s));
  return (int)sheets_.size() - 1;
}

bool Builder::primitive(const Glb& glb, const Json& p, const std::vector<int>& joints, int part, Prim* out) {
  const Json& a = p["attributes"];
  std::vector<float> pos, normal, uv, color, weight;
  std::vector<int> bone, idx;
  int width = 0, bones = 0, weights = 0;
  if (!glb.floats(a["POSITION"], DON_MOST_VERTS, &pos, &width) || width != 3) return false;
  const size_t n = pos.size() / 3;
  // A Don is a metre tall; what these are multiplied by later must stay a number that fits.
  const auto within = [](const std::vector<float>& all, float most) {
    for (float v : all)
      if (fabsf(v) > most) return false;
    return true;
  };
  if (!within(pos, 100)) return false;
  if (a["NORMAL"].type != Json::NONE && (!glb.floats(a["NORMAL"], DON_MOST_VERTS, &normal, &width) || width != 3 || normal.size() < 3 * n)) return false;
  if (a["TEXCOORD_0"].type != Json::NONE && (!glb.floats(a["TEXCOORD_0"], DON_MOST_VERTS, &uv, &width) || width != 2 || uv.size() < 2 * n)) return false;
  int colors = 0;
  if (a["COLOR_0"].type != Json::NONE && (!glb.floats(a["COLOR_0"], DON_MOST_VERTS, &color, &colors) || colors < 2 || color.size() < (size_t)colors * n)) return false;
  if (a["JOINTS_0"].type != Json::NONE && a["WEIGHTS_0"].type != Json::NONE) {
    if (!glb.ints(a["JOINTS_0"], DON_MOST_VERTS, &bone, &bones) || !glb.floats(a["WEIGHTS_0"], DON_MOST_VERTS, &weight, &weights)) return false;
    if (!within(weight, 4) || bones != 4 || weights != 4 || bone.size() < 4 * n || weight.size() < 4 * n) return false;
  }
  if (p["indices"].type != Json::NONE) {
    if (!glb.ints(p["indices"], DON_MOST_CORNERS, &idx, &width) || width != 1) return false;
  } else {
    for (size_t i = 0; i < n; ++i) idx.push_back((int)i);
  }
  static const float NONE[16] = {0};
  const int still = joint(-1, NONE, true);
  if (still < 0) return false;
  out->v.resize(n);
  for (size_t i = 0; i < n; ++i) {
    DonVertex& v = out->v[i];
    memset(&v, 0, sizeof v);
    v.px = pos[3 * i];
    v.py = pos[3 * i + 1];
    v.pz = pos[3 * i + 2];
    if (!normal.empty()) {
      v.nx = normal[3 * i];
      v.ny = normal[3 * i + 1];
      v.nz = normal[3 * i + 2];
    }
    if (!uv.empty()) {
      v.u = uv[2 * i];
      v.v = uv[2 * i + 1];
    }
    v.thick = color.empty() ? 1.0f : color[(size_t)colors * i + 1];
    // DonSkinning.Skin: what has no weight in a joint that is there stays where the file has it.
    float total = 0;
    for (size_t k = 0; !bone.empty() && k < 4; ++k) {
      const int j = bone[4 * i + k];
      if (weight[4 * i + k] <= 0 || j < 0 || (size_t)j >= joints.size()) continue;
      v.j[k] = (uint8_t)joints[(size_t)j];
      v.w[k] = weight[4 * i + k];
      total += v.w[k];
    }
    if (total <= 0) {
      v.j[0] = (uint8_t)still;
      v.w[0] = 1;
    }
  }
  for (size_t i = 0; i + 2 < idx.size(); i += 3) {
    for (size_t k = 0; k < 3; ++k)
      if (idx[i + k] < 0 || (size_t)idx[i + k] >= n) return false;
    if (idx[i] == idx[i + 1] || idx[i] == idx[i + 2] || idx[i + 1] == idx[i + 2]) continue;
    for (size_t k = 0; k < 3; ++k) out->idx.push_back((uint16_t)idx[i + k]);
  }
  out->part = part;
  return true;
}

bool Builder::part(const std::vector<uint8_t>& file, bool normalize_face, bool still) {
  // Nothing of a part that turns out to be broken stays.
  const size_t prims = prims_.size(), sheets = sheets_.size();
  const std::vector<DonJoint> had = joints_;
  const auto broken = [&] {
    prims_.resize(prims);
    sheets_.resize(sheets);
    joints_ = had;
    return false;
  };
  Glb glb;
  if (!glb.parse(file.data(), file.size())) return false;
  bool mini;
  const std::vector<Material> materials = read_materials(glb, &mini);
  std::vector<int> joints;
  if (!glb["skins"].items.empty()) {
    const Json& skin = glb["skins"].items[0];
    std::vector<float> bind;
    int width = 0;
    const std::vector<Json>& names = skin["joints"].items;
    if (names.size() > DON_MOST_BONES) return false;
    if (skin["inverseBindMatrices"].type != Json::NONE &&
        (!glb.floats(skin["inverseBindMatrices"], DON_MOST_BONES, &bind, &width) || width != 16 || bind.size() < 16 * names.size())) return false;
    for (float v : bind)
      if (fabsf(v) > 100) return false;
    static const float SAME[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    for (size_t j = 0; j < names.size(); ++j) {
      const std::string& name = glb.item("nodes", names[j])["name"].text;
      int of = -1;
      for (int k = 0; k < nbones_; ++k)
        if (!strncmp(bones_[k].name, name.c_str(), sizeof bones_[k].name)) of = k;
      const int at = joint(of, bind.empty() ? SAME : &bind[16 * j], still);
      if (at < 0) return broken();
      joints.push_back(at);
    }
  }
  for (const Json& mesh : glb["meshes"].items)
    for (const Json& p : mesh["primitives"].items) {
      if (p["mode"].type != Json::NONE && p["mode"].number != 4) continue;
      const int material = glb_index(p["material"], 1 << 16);
      if (material < 0 || (size_t)material >= materials.size()) continue;  // Chara3D.Draw passes it over
      const Material& m = materials[(size_t)material];
      Prim prim;
      if (prims_.size() == DON_MOST_PRIMS || !primitive(glb, p, joints, m_->parts, &prim)) return broken();
      if (prim.idx.empty()) continue;
      prim.stage = m.face ? DON_FACE : m.blend ? DON_BLEND : DON_OPAQUE;
      prim.two_sided = m.two_sided;
      prim.sheet = sheet(glb, m, m_->parts);
      if (prim.sheet < 0) return broken();
      if (m.face) {  // DonPart.FitFacePlane
        float least[3], most[3];
        for (int c = 0; c < 3; ++c) least[c] = most[c] = (&prim.v[0].px)[c];
        for (const DonVertex& v : prim.v)
          for (int c = 0; c < 3; ++c) {
            least[c] = std::min(least[c], (&v.px)[c]);
            most[c] = std::max(most[c], (&v.px)[c]);
          }
        const float size = std::max(most[0] - least[0], most[1] - least[1]);
        if (size > 0.0001f) {
          const float plate = normalize_face || size > FACE_PLANE * 1.02f ? FACE_PLANE : size;
          const float factor = (mini ? plate : plate * FACE_SCALE) / size;
          for (DonVertex& v : prim.v)
            for (int c = 0; c < 3; ++c) {
              const float centre = (least[c] + most[c]) * 0.5f;
              (&v.px)[c] = centre + ((&v.px)[c] - centre) * factor;
            }
        }
      }
      prims_.push_back(std::move(prim));
    }
  ++m_->parts;
  return true;
}

bool plain_sheet(int sheet, const DonLook& look, Pixels* out) {
  if (!skin_sheet(sheet ? "don/facehip_raw.png" : "don/body_raw.png", out)) return false;
  recolor(out, look);
  if (!sheet) more_rows(out, 8);
  return true;
}

bool Builder::stand_in(const DonModel* plain, bool face) {
  if (!plain) return false;
  std::vector<int> joints;
  for (int k = 0; k < plain->njoint; ++k) {
    DonJoint j;
    memset(&j, 0, sizeof j);
    j.of = plain->joint[k].of;
    for (int c = 0; c < 12; c += 5) j.fix[c] = 1;
    joints.push_back(joint(j));
    if (joints.back() < 0) return false;
  }
  std::vector<Prim> prims;
  std::vector<Sheet> sheets;
  for (int i = 0; i < plain->nprim; ++i) {
    const DonPrim& from = plain->prim[i];
    if ((from.stage == DON_FACE) != face) continue;
    Prim prim;
    prim.v.assign(from.verts, from.verts + from.vcount);
    for (DonVertex& v : prim.v)
      for (uint8_t& j : v.j) j = (uint8_t)joints[j];
    prim.idx.assign(from.idx, from.idx + from.icount);
    prim.part = m_->parts;
    prim.stage = from.stage;
    prim.two_sided = from.two_sided;
    prim.sheet = (int)(sheets_.size() + sheets.size());
    Sheet s;
    s.part = m_->parts;
    s.face = face;
    if (!face && !plain_sheet(from.sheet, look_, &s.px)) return false;
    sheets.push_back(std::move(s));
    prims.push_back(std::move(prim));
  }
  if (prims.empty() || prims_.size() + prims.size() > DON_MOST_PRIMS || sheets_.size() + sheets.size() > DON_MOST_SHEETS) return false;
  for (Prim& prim : prims) prims_.push_back(std::move(prim));
  for (Sheet& s : sheets) sheets_.push_back(std::move(s));
  ++m_->parts;
  return true;
}

// What of a sheet a triangle may show, its neighbours for the filter with it: the least and the most opaque texel.
void alphas(const Pixels& px, const float (*uv)[2], int* least, int* most, long* seen) {
  *least = 255;
  *most = 0;
  float x[3], y[3];
  for (int k = 0; k < 3; ++k) {
    x[k] = uv[k][0] * (float)px.w - 0.5f;
    y[k] = uv[k][1] * (float)px.h - 0.5f;
  }
  const float top = std::min(y[0], std::min(y[1], y[2])), bottom = std::max(y[0], std::max(y[1], y[2]));
  const float left = std::min(x[0], std::min(x[1], x[2])), right = std::max(x[0], std::max(x[1], x[2]));
  if (bottom - top > 4.0f * (float)px.h || right - left > 4.0f * (float)px.w || fabsf(top) > 1e6f || fabsf(left) > 1e6f || *seen <= 0) {
    *least = 0;
    *most = 255;
    return;
  }
  for (int row = (int)floorf(top); row <= (int)floorf(bottom) + 1; ++row) {
    // what of the triangle is between the rows that read this one
    float from = 1e9f, to = -1e9f;
    const float y0 = (float)row - 1, y1 = (float)row + 1;
    for (int k = 0; k < 3; ++k) {
      const int j = (k + 1) % 3;
      if (y[k] >= y0 && y[k] <= y1) {
        from = std::min(from, x[k]);
        to = std::max(to, x[k]);
      }
      for (const float at : {y0, y1})
        if ((y[k] < at) != (y[j] < at)) {
          const float cut = x[k] + (x[j] - x[k]) * (at - y[k]) / (y[j] - y[k]);
          from = std::min(from, cut);
          to = std::max(to, cut);
        }
    }
    if (from > to) continue;
    *seen -= (long)(to - from) + 2;
    const uint32_t* line = &px.px[(size_t)(((row % px.h) + px.h) % px.h * px.w)];
    for (int c = (int)floorf(from); c <= (int)floorf(to) + 1; ++c) {
      const int a = (int)(line[((c % px.w) + px.w) % px.w] >> 24);
      *least = std::min(*least, a);
      *most = std::max(*most, a);
    }
    if (!*least && *most == 255) return;
  }
}

// DonModel.shader leaves the clear texels out, and what is behind them is seen. The console has no such shader (they
// would hide it), so the triangles that show nothing else are left out here, and those with some are cut into smaller
// ones first: each once, if it is larger than 4 x 4 of the target's pixels or so.
void Builder::split(Prim* p, const Pixels& px) {
  struct Tri { uint16_t v[3]; int level; };
  std::vector<Tri> left;
  std::map<std::pair<uint16_t, uint16_t>, uint16_t> halves;
  const auto half = [&](uint16_t a, uint16_t b) {
    const auto key = a < b ? std::make_pair(a, b) : std::make_pair(b, a);
    const auto found = halves.find(key);
    if (found != halves.end()) return found->second;
    p->mid.push_back({{key.first, key.second}});
    p->uv.emplace_back((p->uv[a].first + p->uv[b].first) * 0.5f, (p->uv[a].second + p->uv[b].second) * 0.5f);
    p->size.emplace_back((p->size[a].first + p->size[b].first) * 0.5f, (p->size[a].second + p->size[b].second) * 0.5f);
    const uint16_t at = (uint16_t)(p->uv.size() - 1);
    halves[key] = at;
    return at;
  };
  for (size_t i = 0; i + 2 < p->idx.size(); i += 3) left.push_back({{p->idx[i], p->idx[i + 1], p->idx[i + 2]}, 0});
  for (size_t at = 0; at < left.size(); ++at) {
    const Tri t = left[at];
    float uv[3][2];
    for (int k = 0; k < 3; ++k) {
      uv[k][0] = p->uv[t.v[k]].first;
      uv[k][1] = p->uv[t.v[k]].second;
    }
    int least, most;
    alphas(px, uv, &least, &most, &seen_);
    if (!most) continue;
    if (least == 255) {
      p->solid.insert(p->solid.end(), t.v, t.v + 3);
      continue;
    }
    const auto &a = p->size[t.v[0]], &b = p->size[t.v[1]], &c = p->size[t.v[2]];
    const float area = 0.5f * fabsf((b.first - a.first) * (c.second - a.second) - (c.first - a.first) * (b.second - a.second));
    const float flat = std::max(fabsf(b.first - a.first) + fabsf(b.second - a.second), fabsf(c.first - a.first) + fabsf(c.second - a.second));
    if (least || t.level == 1 || std::max(area, flat * flat * 0.25f) < 16.0f || p->mid.size() + 3 > mids_) {
      p->clear.insert(p->clear.end(), t.v, t.v + 3);
      continue;
    }
    const uint16_t ab = half(t.v[0], t.v[1]), bc = half(t.v[1], t.v[2]), ca = half(t.v[2], t.v[0]);
    left.push_back({{t.v[0], ab, ca}, t.level + 1});
    left.push_back({{ab, t.v[1], bc}, t.level + 1});
    left.push_back({{ca, bc, t.v[2]}, t.level + 1});
    left.push_back({{ab, bc, ca}, t.level + 1});
  }
}

int alpha_at(const Pixels& px, float u, float v) {
  const float x = u * (float)px.w - 0.5f, y = v * (float)px.h - 0.5f;
  if (fabsf(x) > 1e6f || fabsf(y) > 1e6f) return 255;
  const int ix = (int)floorf(x), iy = (int)floorf(y);
  float sum = 0;
  for (int k = 0; k < 4; ++k) {
    const int tx = (((ix + (k & 1)) % px.w) + px.w) % px.w, ty = (((iy + (k >> 1)) % px.h) + px.h) % px.h;
    const float fx = x - (float)ix, fy = y - (float)iy;
    sum += (k & 1 ? fx : 1 - fx) * (k >> 1 ? fy : 1 - fy) * (float)(px.px[(size_t)(ty * px.w + tx)] >> 24);
  }
  return (int)(sum + 0.5f);
}

template <typename T>
T* kept(DonModel* m, const std::vector<T>& from) {
  T* p = (T*)malloc((from.size() + 1) * sizeof(T));
  if (p && !from.empty()) memcpy(p, from.data(), from.size() * sizeof(T));
  return don_model_hold(m, p) ? p : nullptr;
}

bool Builder::finish(const Pixels& faces, bool still) {
  if (prims_.empty()) return false;
  size_t posed = 0, corners = 0;
  for (Prim& p : prims_) {
    posed += p.v.size();
    corners += p.idx.size();
    Sheet& s = sheets_[(size_t)p.sheet];
    for (const DonVertex& v : p.v) {
      p.uv.emplace_back(v.u, v.v);
      p.size.emplace_back(v.px * TARGET, v.py * TARGET);
    }
    for (size_t i = 0; i + 2 < p.idx.size(); i += 3) {
      const DonVertex &a = p.v[p.idx[i]], &b = p.v[p.idx[i + 1]], &c = p.v[p.idx[i + 2]];
      const float e[2][3] = {{b.px - a.px, b.py - a.py, b.pz - a.pz}, {c.px - a.px, c.py - a.py, c.pz - a.pz}};
      const float cross[3] = {e[0][1] * e[1][2] - e[0][2] * e[1][1], e[0][2] * e[1][0] - e[0][0] * e[1][2], e[0][0] * e[1][1] - e[0][1] * e[1][0]};
      s.pixels += 0.5 * sqrtf(cross[0] * cross[0] + cross[1] * cross[1] + cross[2] * cross[2]) * TARGET * TARGET;
      s.texels += 0.5 * fabs((double)(b.u - a.u) * (c.v - a.v) - (double)(c.u - a.u) * (b.v - a.v)) * s.px.w * s.px.h;
    }
  }
  if (posed > DON_MOST_VERTS || corners > DON_MOST_CORNERS) return false;
  mids_ = DON_MOST_VERTS - posed;
  // Upstream's sheets have mipmaps, and this GPU's reads two texels each way: a sheet with more than one to a pixel of
  // the target, two to one of the screen, is halved. And then the largest, until all fit.
  for (Sheet& s : sheets_) {
    if (s.face) {
      s.px = faces;
      continue;
    }
    int w = s.px.w, h = s.px.h;
    double texels = s.texels;
    while (std::max(w, h) > 256 && std::min(w, h) > 8 && s.pixels > 0 && texels >= s.pixels) {
      w /= 2;
      h /= 2;
      texels /= 4;
    }
    shrink(&s.px, w, h);
  }
  for (;;) {
    size_t all = 0;
    Sheet* largest = nullptr;
    for (Sheet& s : sheets_) {
      all += s.px.px.size() * 4 * 3;
      if (!s.face && (!largest || s.px.px.size() > largest->px.px.size())) largest = &s;
    }
    if (all <= SHEETS_BYTES || !largest || largest->px.px.size() <= 64 * 64) break;
    shrink(&largest->px, std::max(1, largest->px.w / 2), std::max(1, largest->px.h / 2));
  }
  m_->own = (DonVertex*)malloc((posed + 1) * sizeof(DonVertex));
  if (!m_->own) return false;
  DonVertex* at = m_->own;
  for (Prim& p : prims_) {
    const Sheet& s = sheets_[(size_t)p.sheet];
    uint32_t all = 0xFFFFFFFFu;
    for (uint32_t c : s.px.px) all &= c;
    if (p.stage == DON_FACE) p.clear = p.idx;  // it keeps its clear texels (_AlphaClip 0)
    else if (all >> 24 == 255) p.solid = p.idx;
    else split(&p, s.px);
    mids_ -= p.mid.size();
    DonPrim* to = &m_->prim[m_->nprim++];
    to->part = p.part;
    to->stage = p.stage;
    to->sheet = p.sheet;
    to->two_sided = p.two_sided;
    to->verts = at;
    memcpy(at, p.v.data(), p.v.size() * sizeof *at);
    at += p.v.size();
    to->mids = (int)p.mid.size();
    to->vcount = (int)(p.v.size() + p.mid.size());
    to->solid = (int)p.solid.size();
    p.solid.insert(p.solid.end(), p.clear.begin(), p.clear.end());
    to->icount = (int)p.solid.size();
    to->idx = kept(m_, p.solid);
    if (!to->idx) return false;
    if (to->mids) {
      static_assert(sizeof(p.mid[0]) == 2 * sizeof(uint16_t), "DonPrim.mid");
      to->mid = (const uint16_t(*)[2])kept(m_, p.mid);
      if (!to->mid) return false;
    }
    if (to->solid < to->icount && p.stage != DON_FACE) {
      std::vector<uint8_t> alpha;
      for (const auto& uv : p.uv) alpha.push_back((uint8_t)alpha_at(s.px, uv.first, uv.second));
      to->alpha = kept(m_, alpha);
      if (!to->alpha) return false;
    }
    p = Prim();  // its memory, before the next one's
  }
  for (Sheet& s : sheets_) {
    if (!sheet_of(s.px, &m_->sheet[m_->nsheet++], still ? 1 : 3)) return false;
    s.px = Pixels();
  }
  m_->njoint = (int)joints_.size();
  memcpy(m_->joint, joints_.data(), joints_.size() * sizeof *m_->joint);
  m_->faces = faces.w > 0 ? std::max(1, faces.h / faces.w) : 1;
  return don_model_finish(m_) != 0;
}

// cos/0 in other colours: the baked one with sheets of its own.
bool plain_model(const DonModel* plain, const DonLook& look, const Pixels& faces, DonModel* m) {
  Pixels body, hip;
  if (!plain || !plain_sheet(0, look, &body) || !plain_sheet(1, look, &hip)) return false;
  m->parts = plain->parts;
  m->nprim = plain->nprim;
  m->njoint = plain->njoint;
  memcpy(m->prim, plain->prim, sizeof m->prim);
  memcpy(m->joint, plain->joint, sizeof m->joint);
  for (const Pixels* px : {(const Pixels*)&body, (const Pixels*)&hip, &faces})
    if (!sheet_of(*px, &m->sheet[m->nsheet++])) return false;
  for (int i = 0; i < m->nprim; ++i)
    m->prim[i].solid = m->prim[i].stage != DON_FACE && m->sheet[m->prim[i].sheet].opaque ? m->prim[i].icount : 0;
  m->faces = faces.w > 0 ? std::max(1, faces.h / faces.w) : 1;
  return don_model_finish(m) != 0;
}

void tell(const DonDress& dress, int file, const char* what) {
  int id;
  const char* const kind = don_look_kind(&dress.look, file, &id);
  log_line("the Don's %s %d: %s", kind, id, what);
  (void)kind, (void)what;
}

bool file_of(const DonDress& dress, int file, std::vector<uint8_t>* out) {
  if (dress.path[file][0] && read_file(dress.path[file], out)) return true;
  if (don_look_needs(&dress.look, file)) tell(dress, file, dress.path[file][0] ? "its file cannot be read" : "the site named no file for it");
  return false;
}

// A part of the Don from its file. What cannot be used is as good as not there.
bool part_of(const DonDress& dress, int file, bool normalize_face, Builder* to) {
  std::vector<uint8_t> bytes;
  if (!file_of(dress, file, &bytes)) return false;
  if (to->part(bytes, normalize_face, false)) return true;
  tell(dress, file, "its file has no model that can be shown");
  return false;
}

void read_puchi(const DonDress& dress, DonOutfit* o) {
  std::vector<uint8_t> file;
  if (dress.look.puchi <= 0 || !file_of(dress, DON_FILE_PUCHI, &file)) return;
  if (file.size() >= 4 && !memcmp(file.data(), "OTAN", 4)) {
    std::vector<uint8_t>().swap(file);
    uint8_t full[3][256];
    tinted(2, full);
    o->puchi_anim = otanim_open_site(dress.path[DON_FILE_PUCHI], DON_PUCHI_CLIPS, OTANIM_CLIPS, full);
    return;
  }
  Pixels px;
  if (!decode(file.data(), file.size(), &px)) return;
  // A frame is shown 112 pixels tall (DonView.DrawPuchi: 150 * 1.5 of the layout's units).
  int w = px.w, h = px.h;
  while (h > 256 && !(w & 1) && !(h & 3)) {
    w /= 2;
    h /= 2;
  }
  shrink(&px, w, h);
  if (!sheet_of(px, &o->puchi)) o->puchi.w = 0;
}

bool build(const DonDress& dress, const DonModel* plain, const DonBone* bones, int nbones, DonOutfit* o) {
  const DonLook& look = dress.look;
  Pixels faces;
  std::vector<uint8_t> file;
  // Chara3D.SetPaint: a makeup that is not here changes nothing.
  if (look.paint > 0 && file_of(dress, DON_FILE_PAINT, &file) && !decode(file.data(), file.size(), &faces)) faces = Pixels();
  if (faces.px.empty() && !skin_sheet("don/face.png", &faces)) return false;
  bool made = false;
  if (look.cos > 0 || !look.costume) {
    Builder builder(&o->model, look, bones, nbones);
    std::vector<uint8_t>().swap(file);
    bool any = part_of(dress, DON_FILE_MODEL, false, &builder);
    if (!look.costume) {
      // Chara3D takes body/0 and head/0 for those that are not there. Where not even they are, upstream's Don goes
      // without: a face alone in the air. Here the plain Don's own stand in, which look the same.
      if (!any) any = builder.stand_in(plain, false);
      if (part_of(dress, DON_FILE_HEAD, true, &builder) || (!builder.faced() && builder.stand_in(plain, true))) any = true;
    }
    made = any && builder.finish(faces, false);
    if (!made) don_model_free(&o->model);
  }
  // What is not there, or too much, is cos/0.
  if (!made && !plain_model(plain, look, faces, &o->model)) return false;
  if (look.background > 0 && file_of(dress, DON_FILE_BACKGROUND, &file)) {
    Builder builder(&o->back, look, bones, nbones);
    if (!builder.part(file, false, true) || !builder.finish(faces, true)) don_model_free(&o->back);
  }
  std::vector<uint8_t>().swap(file);
  read_puchi(dress, o);
  return true;
}

}  // namespace

extern "C" {

DonOutfit* don_outfit_read(const DonDress* dress, const DonModel* plain, const DonBone* bones, int nbones) {
  if (!bones || nbones <= 0) return nullptr;
  DonOutfit* o = (DonOutfit*)calloc(1, sizeof *o);
  if (!o) return nullptr;
  o->look = dress->look;
  bool made = false;
  try {
    made = build(*dress, plain, bones, nbones, o);
  } catch (const std::bad_alloc&) {
  }
  if (made) return o;
  don_outfit_free(o);
  return nullptr;
}

int don_outfit_ready(DonOutfit* o) {
  DonModel* const models[2] = {&o->model, &o->back};
  for (DonModel* m : models) {
    const int is = m->nprim ? don_model_textures(m, 1) : 1;
    if (is != 1) return is;
  }
  for (int t = 0; o->puchi.w && t < 3; ++t)
    if (!o->puchi.tex[t]) {
      o->puchi.tex[t] = gfx_texture_create(o->puchi.px[t], o->puchi.w, o->puchi.h);
      free(o->puchi.px[t]);
      o->puchi.px[t] = nullptr;
      return o->puchi.tex[t] ? 0 : -1;
    }
  return !o->puchi_anim || otanim_make_texture(o->puchi_anim) ? 1 : -1;
}

unsigned don_outfit_texture_bytes(const DonOutfit* o) {
  return don_model_texture_bytes(&o->model) + don_model_texture_bytes(&o->back) + 3u * 4u * (unsigned)(o->puchi.w * o->puchi.h) +
         (o->puchi_anim ? otanim_texture_bytes(o->puchi_anim) : 0);
}

void don_outfit_free(DonOutfit* o) {
  if (!o) return;
  don_model_free(&o->model);
  don_model_free(&o->back);
  for (int t = 0; t < 3; ++t) {
    free(o->puchi.px[t]);
    if (o->puchi.tex[t]) gfx_texture_free(o->puchi.tex[t]);
  }
  otanim_free(o->puchi_anim);
  free(o);
}

}  // extern "C"
