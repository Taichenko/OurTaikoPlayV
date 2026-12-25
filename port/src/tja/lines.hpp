// The lines of a TJA file as TJAParser v0.24.0 has them (TjaLines.cs), for all that reads one: tja.cpp for the charts,
// app/src/songlib.cpp for the names.
#ifndef OT_TJA_LINES_HPP
#define OT_TJA_LINES_HPP

#include <cstddef>
#include <string>

namespace ot {
namespace tja {

inline std::string trim(const std::string& s) {
  std::size_t a = 0, b = s.size();
  while (a < b && (unsigned char)s[a] <= 0x20) ++a;
  while (b > a && (unsigned char)s[b - 1] <= 0x20) --b;
  return s.substr(a, b - a);
}

inline std::string upper(std::string s) {
  for (char& c : s)
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
  return s;
}

// The lines one after another, trimmed and without comments: `//` runs to the end of its line, `/* */` over as many as
// it likes, or to the end of the file, and leaves a space.
class Lines {
 public:
  Lines(const char* text, std::size_t size) : text_(text), size_(size) {
    if (at("\xEF\xBB\xBF", 0, size)) next_ = 3;
  }

  bool next(std::string* line) {
    if (next_ > size_) return false;
    const std::size_t from = next_;
    std::size_t to = from;
    while (to < size_ && text_[to] != '\n') ++to;
    next_ = to + 1;
    line->clear();
    for (std::size_t i = from; i < to; ++i) {
      if (comment_) {
        if (!at("*/", i, to)) continue;
        comment_ = false;
        *line += ' ';
        ++i;
      } else if (at("//", i, to)) {
        break;
      } else if (at("/*", i, to)) {
        comment_ = true;
        ++i;
      } else {
        *line += text_[i];
      }
    }
    *line = trim(*line);
    return true;
  }

 private:
  bool at(const char* what, std::size_t i, std::size_t to) const {
    for (; *what; ++what, ++i)
      if (i >= to || text_[i] != *what) return false;
    return true;
  }

  const char* text_;
  std::size_t size_, next_ = 0;
  bool comment_ = false;
};

}  // namespace tja
}  // namespace ot

#endif  // OT_TJA_LINES_HPP
