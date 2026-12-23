#include "charset.h"

#include <cstdint>

#include "cp932_table.h"

namespace {

void put(std::string& out, uint32_t c) {
  if (c < 0x80) out += (char)c;
  else if (c < 0x800) out += (char)(0xC0 | c >> 6), out += (char)(0x80 | (c & 63));
  else if (c < 0x10000) out += (char)(0xE0 | c >> 12), out += (char)(0x80 | (c >> 6 & 63)), out += (char)(0x80 | (c & 63));
  else out += (char)(0xF0 | c >> 18), out += (char)(0x80 | (c >> 12 & 63)), out += (char)(0x80 | (c >> 6 & 63)), out += (char)(0x80 | (c & 63));
}

bool is_utf8(const std::string& s) {
  for (size_t i = 0; i < s.size();) {
    const uint8_t b = (uint8_t)s[i];
    const int more = b < 0x80 ? 0 : b >= 0xC2 && b < 0xE0 ? 1 : (b & 0xF0) == 0xE0 ? 2 : b >= 0xF0 && b < 0xF5 ? 3 : -1;
    if (more < 0 || i + (size_t)more >= s.size()) return false;
    uint32_t c = more ? b & (0x3Fu >> more) : b;
    for (int k = 1; k <= more; ++k) {
      const uint8_t next = (uint8_t)s[i + (size_t)k];
      if ((next & 0xC0) != 0x80) return false;
      c = c << 6 | (next & 0x3Fu);
    }
    if ((more == 2 && (c < 0x800 || (c >= 0xD800 && c < 0xE000))) || (more == 3 && (c < 0x10000 || c > 0x10FFFF))) return false;
    i += (size_t)more + 1;
  }
  return true;
}

std::string from_utf16(const std::string& s, int high) {
  auto unit = [&](size_t i) { return (uint32_t)(uint8_t)s[i + (size_t)high] | (uint32_t)(uint8_t)s[i + (size_t)!high] << 8; };
  std::string out;
  for (size_t i = 2; i + 1 < s.size(); i += 2) {
    uint32_t c = unit(i);
    if (c >= 0xD800 && c < 0xE000) {
      const uint32_t low = c < 0xDC00 && i + 3 < s.size() ? unit(i + 2) : 0;
      if (low >= 0xDC00 && low < 0xE000) {
        c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
        i += 2;
      } else {
        c = 0xFFFD;
      }
    }
    put(out, c);
  }
  return out;
}

std::string from_932(const std::string& s) {
  std::string out;
  for (size_t i = 0; i < s.size(); ++i) {
    const uint32_t b = (uint8_t)s[i];
    if (b <= 0x80) put(out, b);
    else if (b >= 0xA1 && b <= 0xDF) put(out, 0xFF61 + b - 0xA1);
    else {
      const uint32_t row = b >= 0x81 && b < 0xA0 ? b - 0x81 : b >= 0xE0 && b < 0xFD ? b - 0xE0 + 31 : 60;
      const uint32_t trail = i + 1 < s.size() ? (uint8_t)s[i + 1] : 0;
      const uint32_t c = row < 60 && trail >= 0x40 && trail < 0xFD ? CP932[row * 189 + trail - 0x40] : 0;
      put(out, c ? c : 0xFFFD);
      if (c) ++i;
    }
  }
  return out;
}

}  // namespace

std::string text_as_utf8(const std::string& bytes) {
  if (bytes.compare(0, 3, "\xEF\xBB\xBF") == 0) return bytes.substr(3);
  if (bytes.compare(0, 2, "\xFF\xFE") == 0) return from_utf16(bytes, 0);
  if (bytes.compare(0, 2, "\xFE\xFF") == 0) return from_utf16(bytes, 1);
  return is_utf8(bytes) ? bytes : from_932(bytes);
}
