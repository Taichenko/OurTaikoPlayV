// The lines of a TJA file as TJAParser v0.24.0 has them (TjaLines.cs), for all that reads one: tja.cpp for the charts,
// app/src/songlib.cpp for the names.
#ifndef OT_TJA_LINES_HPP
#define OT_TJA_LINES_HPP

#include <cstddef>
#include <cstring>
#include <string>
#include <utility>

namespace ot {
namespace tja {

// How many bytes the white space at `i` has (char.IsWhiteSpace), 0 where there is none. The text is UTF-8.
inline std::size_t space_at(const std::string& s, std::size_t i) {
  const auto byte = [&](std::size_t k) { return k < s.size() ? (unsigned char)s[k] : 0u; };
  const unsigned a = byte(i), b = byte(i + 1), c = byte(i + 2);
  if (a < 0x80) return i < s.size() && (a == ' ' || (a >= 9 && a <= 13));
  if (a == 0xC2) return b == 0x85 || b == 0xA0 ? 2 : 0;
  const unsigned wide = a >= 0xE1 && a <= 0xE3 && (b & 0xC0) == 0x80 && (c & 0xC0) == 0x80 ? (a & 15) << 12 | (b & 63) << 6 | (c & 63) : 0;
  return wide == 0x1680 || (wide >= 0x2000 && wide <= 0x200A) || wide == 0x2028 || wide == 0x2029 || wide == 0x202F || wide == 0x205F || wide == 0x3000 ? 3 : 0;
}

inline std::string trim(const std::string& s) {
  std::size_t a = 0, b = s.size();
  while (const std::size_t n = space_at(s, a)) a += n;
  for (std::size_t before = b; b > a; b = before) {
    before = b - 1;
    while (before > a && ((unsigned char)s[before] & 0xC0) == 0x80) --before;
    if (space_at(s, before) != b - before) break;
  }
  return s.substr(a, b - a);
}

inline std::string upper(std::string s) {
  for (char& c : s)
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
  return s;
}

enum class LineKind { Header, Start, End, Body, Other };

struct Line {
  LineKind kind = LineKind::Other;
  std::string text;        // trimmed, never empty; none for an End that is not written
  std::string key, value;  // a header's, the key in upper case; #START's player
};

// The lines one after another, without comments: `//` runs to the end of its line, `/* */` over as many as it likes, or
// to the end of the file, and leaves a space. A block without #END ends at the next COURSE:, #START or the file's end.
class Lines {
 public:
  Lines(const char* text, std::size_t size) : text_(text), size_(size) {
    while (at("\xEF\xBB\xBF", next_, size)) next_ += 3;
  }

  bool next(Line* line) {
    if (!waiting_) {
      do {
        if (!read(&text_line_)) {
          line->kind = LineKind::End;
          line->text.clear();
          return std::exchange(in_block_, false);
        }
      } while (text_line_.empty());
    }
    waiting_ = false;
    const std::string& s = text_line_;
    const bool start = is_start(s);
    if (in_block_ && (start || is_course(s))) {
      in_block_ = false;
      waiting_ = true;
      line->kind = LineKind::End;
      line->text.clear();
      return true;
    }
    line->text = s;
    if (start) {
      in_block_ = true;
      line->kind = LineKind::Start;
      line->value = upper(trim(s.substr(6)));
    } else if (s.size() == 4 && upper(s) == "#END") {
      in_block_ = false;
      line->kind = LineKind::End;
    } else if (in_block_) {
      line->kind = LineKind::Body;
    } else {
      const std::size_t colon = s.find(':');
      line->kind = colon == std::string::npos ? LineKind::Other : LineKind::Header;
      if (colon == std::string::npos) return true;
      line->key = upper(trim(s.substr(0, colon)));
      line->value = trim(s.substr(colon + 1));
    }
    return true;
  }

 private:
  // Then anything but a letter: `#STARTP1` is another command.
  static bool is_start(const std::string& s) {
    if (s[0] != '#' || upper(s.substr(0, 6)) != "#START") return false;
    const char then = s.size() > 6 ? s[6] : ' ';
    return !((then >= 'A' && then <= 'Z') || (then >= 'a' && then <= 'z'));
  }
  static bool is_course(const std::string& s) {
    if ((s[0] != 'C' && s[0] != 'c') || upper(s.substr(0, 6)) != "COURSE") return false;
    std::size_t i = 6;
    while (const std::size_t n = space_at(s, i)) i += n;
    return i < s.size() && s[i] == ':';
  }

  bool read(std::string* line) {
    if (next_ > size_) return false;
    const std::size_t from = next_;
    std::size_t to = from;
    while (to < size_ && text_[to] != '\n' && text_[to] != '\r') ++to;
    next_ = to + (at("\r\n", to, size_) ? 2 : 1);
    if (!comment_ && !std::memchr(text_ + from, '/', to - from)) {  // as most are
      *line = trim(std::string(text_ + from, to - from));
      return true;
    }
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

  bool at(const char* what, std::size_t i, std::size_t to) const {
    for (; *what; ++what, ++i)
      if (i >= to || text_[i] != *what) return false;
    return true;
  }

  const char* text_;
  std::size_t size_, next_ = 0;
  bool comment_ = false, in_block_ = false;
  std::string text_line_;
  bool waiting_ = false;  // text_line_, for the End before it
};

}  // namespace tja
}  // namespace ot

#endif  // OT_TJA_LINES_HPP
