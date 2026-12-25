#include "glb.h"

#include <cmath>
#include <cstring>
#include <string>

static const size_t JSON_MOST = 192 * 1024;  // a costume's is 24 KB; the animations' would be megabytes

static uint32_t u32(const uint8_t* p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

int glb_index(const Json& v, int most) {
  return v.is_number() && v.number >= 0 && v.number <= most && v.number == std::floor(v.number) ? (int)v.number : -1;
}

bool Glb::parse(const uint8_t* data, size_t size) {
  bin_ = nullptr;
  bin_size_ = 0;
  if (size < 20 || u32(data) != 0x46546C67u || u32(data + 16) != 0x4E4F534Au) return false;
  const size_t text = u32(data + 12);
  if (text > size - 20 || text > JSON_MOST) return false;
  if (!json_parse(std::string((const char*)data + 20, text), &json_) || json_.type != Json::OBJECT) return false;
  const size_t next = 20 + text;
  if (size - next >= 8 && u32(data + next + 4) == 0x004E4942u) {
    bin_ = data + next + 8;
    bin_size_ = size - next - 8;
  }
  return true;
}

const Json& Glb::item(const char* array, const Json& index) const {
  static const Json none;
  const std::vector<Json>& items = json_[array].items;
  const int at = glb_index(index, 1 << 20);
  return at >= 0 && (size_t)at < items.size() ? items[(size_t)at] : none;
}

bool Glb::layout(const Json& accessor, int most, Layout* out) const {
  const Json& a = item("accessors", accessor);
  const Json& view = item("bufferViews", a["bufferView"]);
  if (a.type != Json::OBJECT || view.type != Json::OBJECT || !bin_) return false;
  static const struct { const char* name; int width; } TYPES[] = {{"SCALAR", 1}, {"VEC2", 2}, {"VEC3", 3}, {"VEC4", 4}, {"MAT4", 16}};
  out->width = 0;
  for (const auto& t : TYPES)
    if (a["type"].text == t.name) out->width = t.width;
  out->type = glb_index(a["componentType"], 1 << 16);
  switch (out->type) {
    case 5120: case 5121: out->size = 1; break;
    case 5122: case 5123: out->size = 2; break;
    case 5125: case 5126: out->size = 4; break;
    default: return false;
  }
  const int LARGE = 1 << 30;
  // What is not given is 0; what is there and no sensible number breaks the file.
  const auto number = [&](const Json& v) { return v.type == Json::NONE ? 0 : glb_index(v, LARGE); };
  const int from = number(view["byteOffset"]), more = number(a["byteOffset"]), stride = number(view["byteStride"]);
  out->count = number(a["count"]);
  if (!out->width || from < 0 || more < 0 || stride < 0 || out->count < 0 || out->count > most) return false;
  const size_t element = (size_t)out->width * (size_t)out->size, start = (size_t)from + (size_t)more;
  out->stride = stride > 0 ? (size_t)stride : element;
  if (out->count > 0) {
    if (start > bin_size_ || element > bin_size_ - start) return false;
    if ((size_t)(out->count - 1) > (bin_size_ - start - element) / out->stride) return false;
  }
  out->at = bin_ + (out->count ? start : 0);
  out->normalized = a["normalized"].number != 0;
  return true;
}

bool Glb::floats(const Json& accessor, int most, std::vector<float>* out, int* width) const {
  Layout l;
  if (!layout(accessor, most, &l)) return false;
  *width = l.width;
  out->resize((size_t)l.count * (size_t)l.width);
  for (int i = 0; i < l.count; ++i)
    for (int c = 0; c < l.width; ++c) {
      const uint8_t* p = l.at + (size_t)i * l.stride + (size_t)(c * l.size);
      float v = 0;
      switch (l.type) {
        case 5126: memcpy(&v, p, 4); break;  // the consoles and the hosts are little-endian, as glTF is
        case 5121: v = l.normalized ? (float)p[0] / 255.0f : (float)p[0]; break;
        case 5120: v = l.normalized ? std::fmax((float)(int8_t)p[0] / 127.0f, -1.0f) : (float)(int8_t)p[0]; break;
        case 5123: v = (float)(p[0] | p[1] << 8) / (l.normalized ? 65535.0f : 1.0f); break;
        case 5122: v = l.normalized ? std::fmax((float)(int16_t)(p[0] | p[1] << 8) / 32767.0f, -1.0f) : (float)(int16_t)(p[0] | p[1] << 8); break;
        default: v = (float)u32(p);
      }
      if (!std::isfinite(v) || std::fabs(v) > 1e9f) return false;
      (*out)[(size_t)(i * l.width + c)] = v;
    }
  return true;
}

bool Glb::ints(const Json& accessor, int most, std::vector<int>* out, int* width) const {
  Layout l;
  if (!layout(accessor, most, &l) || l.type == 5126) return false;
  *width = l.width;
  out->resize((size_t)l.count * (size_t)l.width);
  for (int i = 0; i < l.count; ++i)
    for (int c = 0; c < l.width; ++c) {
      const uint8_t* p = l.at + (size_t)i * l.stride + (size_t)(c * l.size);
      int v = 0;
      switch (l.type) {
        case 5121: v = p[0]; break;
        case 5120: v = (int8_t)p[0]; break;
        case 5123: v = p[0] | p[1] << 8; break;
        case 5122: v = (int16_t)(p[0] | p[1] << 8); break;
        default: v = (int)(u32(p) & 0x7FFFFFFFu);
      }
      (*out)[(size_t)(i * l.width + c)] = v;
    }
  return true;
}

bool Glb::image(int index, const uint8_t** at, size_t* size) const {
  Json n;
  n.type = Json::NUMBER;
  n.number = index;
  const Json& view = item("bufferViews", item("images", n)["bufferView"]);
  if (view.type != Json::OBJECT || !bin_) return false;
  const int from = view["byteOffset"].type == Json::NONE ? 0 : glb_index(view["byteOffset"], 1 << 30), length = glb_index(view["byteLength"], 1 << 30);
  if (from < 0 || length <= 0 || (size_t)from > bin_size_ || (size_t)length > bin_size_ - (size_t)from) return false;
  *at = bin_ + from;
  *size = (size_t)length;
  return true;
}
