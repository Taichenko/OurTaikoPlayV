#include "lyric_track.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <map>

namespace {

const double FOREVER = std::numeric_limits<double>::infinity();

// ---------------------------------------------------------------- texts
bool digit(char c) { return c >= '0' && c <= '9'; }
bool letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

// How long the white space at `i` is, 0 for none; char.IsWhiteSpace's that files have.
size_t space_at(const std::string& s, size_t i) {
  const char c = s[i];
  if (c == ' ' || (c >= '\t' && c <= '\r')) return 1;
  if (s.compare(i, 2, "\xC2\xA0") == 0 || s.compare(i, 2, "\xC2\x85") == 0) return 2;
  if (s.compare(i, 3, "\xE3\x80\x80") == 0) return 3;
  return 0;
}

std::string trim_start(const std::string& s) {
  size_t from = 0;
  while (from < s.size()) {
    const size_t n = space_at(s, from);
    if (!n) break;
    from += n;
  }
  return s.substr(from);
}

std::string trim(const std::string& s) {
  const std::string t = trim_start(s);
  size_t to = 0;  // after the last that is none
  for (size_t i = 0; i < t.size();) {
    const size_t n = space_at(t, i);
    i += n ? n : 1;
    if (!n) to = i;
  }
  return t.substr(0, to);
}

std::string lower(std::string s) {
  for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
  return s;
}

std::vector<std::string> split(const std::string& s, char at, size_t most = SIZE_MAX) {
  std::vector<std::string> out;
  size_t from = 0;
  while (out.size() + 1 < most) {
    const size_t to = s.find(at, from);
    if (to == std::string::npos) break;
    out.push_back(s.substr(from, to - from));
    from = to + 1;
  }
  out.push_back(s.substr(from));
  return out;
}

bool number(const std::string& text, float* out) {
  const std::string s = trim(text);
  if (s.empty() || s.find_first_not_of("+-.0123456789eE") != std::string::npos) return false;
  char* end = nullptr;
  const float v = std::strtof(s.c_str(), &end);
  if (*end || !std::isfinite(v)) return false;
  *out = v;
  return true;
}

bool whole(const std::string& text, int* out) {
  const std::string s = trim(text);
  const size_t sign = !s.empty() && (s[0] == '-' || s[0] == '+');
  if (s.size() == sign || s.size() > 11 || s.find_first_not_of("0123456789", sign) != std::string::npos) return false;
  const long long v = std::strtoll(s.c_str(), nullptr, 10);
  if (v < INT_MIN || v > INT_MAX) return false;
  *out = (int)v;
  return true;
}

bool numbers(const std::string& text, std::vector<float>* out) {
  out->clear();
  for (const std::string& part : split(text, ',')) {
    float v;
    if (!number(part, &v)) return false;
    out->push_back(v);
  }
  return true;
}

// ---------------------------------------------------------------- colours
uint32_t rgba(uint32_t r, uint32_t g, uint32_t b, uint32_t a) { return r | g << 8 | b << 16 | a << 24; }
uint32_t with_a(uint32_t c, uint32_t a) { return (c & 0xFFFFFFu) | a << 24; }

// LyricText.AssNumber: &H...&, or a decimal number as SSA has it.
bool ass_number(const std::string& text, uint32_t* out) {
  auto bare = [](std::string s) {
    while (!s.empty() && s.front() == '&') s.erase(0, 1);
    while (!s.empty() && s.back() == '&') s.pop_back();
    return s;
  };
  std::string s = bare(trim(text));
  if (!s.empty() && (s[0] == 'H' || s[0] == 'h')) {
    s = bare(s.substr(1));
    if (s.empty() || s.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return false;
    const size_t first = s.find_first_not_of('0');
    if (first != std::string::npos && s.size() - first > 8) return false;
    *out = (uint32_t)std::strtoul(s.c_str(), nullptr, 16);
    return true;
  }
  const size_t sign = !s.empty() && (s[0] == '-' || s[0] == '+');
  if (s.size() == sign || s.size() > 18 || s.find_first_not_of("0123456789", sign) != std::string::npos) return false;
  *out = (uint32_t)std::strtoll(s.c_str(), nullptr, 10);
  return true;
}

// &HAABBGGRR, its alpha counting how clear it is.
uint32_t style_color(const std::string& text, uint32_t fallback) {
  uint32_t v;
  return ass_number(text, &v) ? with_a(v, 255 - (v >> 24)) : fallback;
}

bool html_color(const std::string& text, uint32_t* out) {
  static const struct { const char* name; uint32_t color; } NAMES[] = {
      {"white", rgba(255, 255, 255, 255)}, {"lime", rgba(0, 255, 0, 255)}, {"cyan", rgba(0, 255, 255, 255)},
      {"red", rgba(255, 0, 0, 255)}, {"yellow", rgba(255, 255, 0, 255)}, {"magenta", rgba(255, 0, 255, 255)},
      {"blue", rgba(0, 0, 255, 255)}, {"black", rgba(0, 0, 0, 255)}};
  std::string s = lower(trim(text));
  for (const auto& known : NAMES)
    if (s == known.name) return *out = known.color, true;
  if (!s.empty() && s[0] == '#') s.erase(0, 1);
  if ((s.size() != 3 && s.size() != 4 && s.size() != 6 && s.size() != 8) || s.find_first_not_of("0123456789abcdef") != std::string::npos) return false;
  if (s.size() < 6) {
    std::string twice;
    for (char c : s) twice += c, twice += c;
    s = twice;
  }
  if (s.size() == 6) s += "ff";
  const uint32_t v = (uint32_t)std::strtoul(s.c_str(), nullptr, 16);
  *out = rgba(v >> 24, v >> 16 & 255, v >> 8 & 255, v & 255);
  return true;
}

// ---------------------------------------------------------------- LyricText
int legacy_alignment(int a) {
  return a >= 1 && a <= 3 ? a : a >= 5 && a <= 7 ? a + 2 : a >= 9 && a <= 11 ? a - 5 : 0;
}

struct Options {
  bool markup = false;                                 // the timed-text tags, not ASS's
  int wrap_style = 0;
  std::function<bool(const std::string&, double*)> word_time;
  std::function<const LyricStyle*(const std::string&)> named;
};

struct Reader {
  LyricLine& line;
  const Options& options;
  uint32_t primary = 0, secondary = 0;
  float size = 0, scale_y = 100, spacing = 0;
  bool italic = false, underline = false, strike = false;
  int italics = 0, underlines = 0, strikes = 0, ruby = 0;
  bool drawing = false, placed = false, aligned = false, faded = false, word_timed = false;
  Karaoke kind = Karaoke::NONE;
  double sung_from = 0, sung_to = 0, next = 0;
  std::vector<uint32_t> colors;
  std::string chunk;

  Reader(LyricLine& l, const Options& o) : line(l), options(o) { from(l.style); }

  void from(const LyricStyle& s) {
    primary = s.primary; secondary = s.secondary;
    size = s.size; scale_y = s.scale_y; spacing = s.spacing;
    italic = s.italic; underline = s.underline; strike = s.strike;
  }

  void flush() {
    if (chunk.empty()) return;
    if (!drawing && !ruby) {
      LyricSpan span;
      span.text = chunk;
      span.primary = primary; span.secondary = secondary;
      span.size = size * scale_y / 100; span.spacing = spacing;
      span.italic = italic || italics; span.underline = underline || underlines; span.strike = strike || strikes;
      span.karaoke = kind; span.sung_from = sung_from; span.sung_to = sung_to;
      line.spans.push_back(span);
    }
    chunk.clear();
  }

  void sung(Karaoke how, double length) {
    kind = how;
    sung_from = next;
    sung_to = next += length;
  }

  static bool flag(const std::string& arg, bool fallback) {
    int v;
    return whole(arg, &v) ? v != 0 : fallback;
  }

  // One override tag. `whole_line`: nothing of the line is written yet, so its border and shadow can change.
  void apply(const std::string& name, const std::string& arg, bool whole_line) {
    LyricStyle& style = line.style;
    uint32_t v;
    float f;
    int n;
    std::vector<float> list;
    if (name == "c" || name == "1c") { if (ass_number(arg, &v)) primary = with_a(v, primary >> 24); }
    else if (name == "2c") { if (ass_number(arg, &v)) secondary = with_a(v, secondary >> 24); }
    else if (name == "3c") { if (whole_line && ass_number(arg, &v)) style.outline = with_a(v, style.outline >> 24); }
    else if (name == "4c") { if (whole_line && ass_number(arg, &v)) style.back = with_a(v, style.back >> 24); }
    else if (name == "alpha") {
      if (!ass_number(arg, &v)) return;
      const uint32_t a = 255 - (v & 255);
      primary = with_a(primary, a);
      secondary = with_a(secondary, a);
      if (whole_line) style.outline = with_a(style.outline, a), style.back = with_a(style.back, a);
    }
    else if (name == "1a") { if (ass_number(arg, &v)) primary = with_a(primary, 255 - (v & 255)); }
    else if (name == "2a") { if (ass_number(arg, &v)) secondary = with_a(secondary, 255 - (v & 255)); }
    else if (name == "3a") { if (whole_line && ass_number(arg, &v)) style.outline = with_a(style.outline, 255 - (v & 255)); }
    else if (name == "4a") { if (whole_line && ass_number(arg, &v)) style.back = with_a(style.back, 255 - (v & 255)); }
    else if (name == "i") italic = flag(arg, style.italic);
    else if (name == "u") underline = flag(arg, style.underline);
    else if (name == "s") strike = flag(arg, style.strike);
    else if (name == "fs") {
      if (!arg.empty() && (arg[0] == '+' || arg[0] == '-')) {
        if (number(arg, &f)) size = std::max(1.0f, size * (1 + f / 10));
      } else {
        size = number(arg, &f) && f > 0 ? f : style.size;
      }
    }
    else if (name == "fscy") scale_y = number(arg, &f) ? f : style.scale_y;
    else if (name == "fscx") { if (whole_line && number(arg, &f)) style.scale_x = f; }
    else if (name == "fsp") spacing = number(arg, &f) ? f : style.spacing;
    else if (name == "bord") { if (whole_line && number(arg, &f)) style.outline_width = std::max(0.0f, f); }
    else if (name == "shad") { if (whole_line && number(arg, &f)) style.shadow = std::max(0.0f, f); }
    else if (name == "an") { if (!aligned && whole(arg, &n) && n >= 1 && n <= 9) line.alignment = n, aligned = true; }
    else if (name == "a") { if (!aligned && whole(arg, &n) && legacy_alignment(n)) line.alignment = legacy_alignment(n), aligned = true; }
    else if (name == "pos") {
      if (placed || !numbers(arg, &list) || list.size() < 2) return;
      line.at = {list[0], list[1]};
      line.placed = placed = true;
    }
    else if (name == "move") {
      if (placed || !numbers(arg, &list) || list.size() < 4) return;
      line.at = {list[0], list[1]};
      line.move_to = {list[2], list[3]};
      line.moves = true;
      if (list.size() >= 6) line.move_start = list[4] / 1000.0, line.move_end = list[5] / 1000.0;
      line.placed = placed = true;
    }
    else if (name == "fad") {
      if (faded || !numbers(arg, &list) || list.size() < 2) return;
      line.fade_in = list[0] / 1000.0;
      line.fade_out = list[1] / 1000.0;
      faded = true;
    }
    else if (name == "fade") {
      if (faded || !numbers(arg, &list) || list.size() < 7) return;
      for (int i = 0; i < 3; ++i) line.fade_alphas[i] = (int)list[(size_t)i];
      for (int i = 0; i < 4; ++i) line.fade_times[i] = list[(size_t)i + 3] / 1000.0;
      line.fades = faded = true;
    }
    else if (name == "k" || name == "K" || name == "kf" || name == "ko") {
      if (number(arg, &f)) sung(name == "k" ? Karaoke::FILL : name == "ko" ? Karaoke::OUTLINE : Karaoke::SWEEP, std::max(0.0f, f) / 100.0);
    }
    else if (name == "r") {
      const LyricStyle* named = arg.empty() || !options.named ? nullptr : options.named(arg);
      from(named ? *named : style);
    }
    else if (name == "p") drawing = whole(arg, &n) && n > 0;
  }

  // An override block's tags in order: \k50 is ("k", "50"), \pos(1,2) is ("pos", "1,2").
  void tags(const std::string& block, bool whole_line) {
    size_t i = block.find('\\');
    while (i != std::string::npos && i < block.size()) {
      const size_t start = ++i;
      if (i < block.size() && digit(block[i])) {
        ++i;
        if (i < block.size() && letter(block[i])) ++i;
      } else {
        while (i < block.size() && letter(block[i])) ++i;
      }
      std::string name = block.substr(start, i - start);
      if (name.size() > 2 && name.compare(0, 2, "fn") == 0) i = start + 2, name = "fn";
      else if (name.size() > 1 && name[0] == 'r') i = start + 1, name = "r";
      size_t end;
      if (i < block.size() && block[i] == '(') {
        int depth = 0;
        for (end = i; end < block.size(); ++end) {
          if (block[end] == '(') ++depth;
          else if (block[end] == ')' && --depth == 0) { ++end; break; }
        }
      } else {
        end = std::min(block.find('\\', i), block.size());
      }
      std::string arg = trim(block.substr(i, end - i));
      if (!arg.empty() && arg[0] == '(') {
        while (!arg.empty() && (arg.front() == '(' || arg.front() == ')')) arg.erase(0, 1);
        while (!arg.empty() && (arg.back() == '(' || arg.back() == ')')) arg.pop_back();
      }
      if (!name.empty()) apply(name, arg, whole_line);
      i = block.find('\\', end);
    }
  }

  static std::string attribute(const std::string& tag, const char* name) {
    const size_t at = lower(tag).find(name), eq = at == std::string::npos ? at : tag.find('=', at);
    if (eq == std::string::npos) return "";
    const std::string rest = trim(tag.substr(eq + 1));
    if (!rest.empty() && (rest[0] == '"' || rest[0] == '\'')) {
      const size_t end = rest.find(rest[0], 1);
      return rest.substr(1, end == std::string::npos || end == 0 ? end : end - 1);
    }
    return rest.substr(0, rest.find(' '));
  }

  // One of the timed-text tags; false for what is none, which stays as text.
  bool markup(const std::string& tag) {
    const std::string low = lower(tag);
    const bool closing = !low.empty() && low[0] == '/';
    const std::string name = closing ? trim(low.substr(1)) : low, head = name.substr(0, name.find_first_of(" .\t"));
    if (head == "b" || head == "lang" || head == "v" || head == "ruby" || head == "span") return true;
    int* depth = head == "i" ? &italics : head == "u" ? &underlines : head == "s" ? &strikes : head == "rt" ? &ruby : nullptr;
    if (depth) {
      flush();
      *depth = std::max(0, *depth + (closing ? -1 : 1));
      return true;
    }
    if (head != "font" && head != "c") return false;
    flush();
    if (closing) {
      if (!colors.empty()) primary = colors.back(), colors.pop_back();
      return true;
    }
    colors.push_back(primary);
    if (head == "font") html_color(attribute(tag, "color"), &primary);
    else for (const std::string& part : split(name, '.')) html_color(part, &primary);
    return true;
  }

  void read(const std::string& text) {
    for (size_t i = 0; i < text.size(); ++i) {
      const char c = text[i];
      if (c == '{') {
        const size_t close = text.find('}', i + 1);
        if (close == std::string::npos) {
          chunk += text.substr(i);
          break;
        }
        const std::string block = text.substr(i + 1, close - i - 1);
        i = close;
        if (block.find('\\') == std::string::npos) continue;
        const bool whole_line = line.spans.empty() && chunk.empty();
        flush();
        tags(block, whole_line);
        continue;
      }
      if (c == '\\' && i + 1 < text.size() && !options.markup) {
        const char n = text[i + 1];
        if (n == 'N' || n == 'n' || n == 'h') {
          if (n == 'h') chunk += "\xC2\xA0";
          else chunk += n == 'N' || options.wrap_style == 2 ? '\n' : ' ';
          ++i;
          continue;
        }
      }
      if (options.markup && c == '<') {
        const size_t close = text.find('>', i + 1);
        if (close != std::string::npos) {
          const std::string tag = trim(text.substr(i + 1, close - i - 1));
          double time;
          if (options.word_time && options.word_time(tag, &time)) {
            flush();
            const double at = time - line.start;
            for (LyricSpan& span : line.spans) if (span.sung_to == FOREVER) span.sung_to = at;
            if (!word_timed)
              for (LyricSpan& span : line.spans) span.karaoke = Karaoke::SWEEP, span.sung_from = 0, span.sung_to = at;
            word_timed = true;
            kind = Karaoke::SWEEP;
            sung_from = at;
            sung_to = FOREVER;
            i = close;
            continue;
          }
          if (markup(tag)) {
            i = close;
            continue;
          }
        }
      }
      if (options.markup && c == '&') {
        static const char* const ENTITIES[][2] = {{"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&nbsp;", "\xC2\xA0"}, {"&lrm;", ""}, {"&rlm;", ""}};
        const char* const* found = nullptr;
        for (const auto& e : ENTITIES) if (text.compare(i, std::strlen(e[0]), e[0]) == 0) found = e;
        if (found) {
          chunk += found[1];
          i += std::strlen(found[0]) - 1;
          continue;
        }
      }
      if (c != '\r') chunk += c;
    }
    flush();
    const double length = line.end - line.start;
    for (LyricSpan& span : line.spans)
      if (span.karaoke != Karaoke::NONE && span.sung_to == FOREVER) span.sung_to = length == FOREVER ? span.sung_from : length;
    while (!line.spans.empty()) {
      std::string& last = line.spans.back().text;
      last.erase(last.find_last_not_of("\n ") + 1);
      if (!last.empty()) break;
      line.spans.pop_back();
    }
  }
};

// ---------------------------------------------------------------- LRC, SRT, WebVTT
// Up to `most` digits at `*at`, which goes on behind them; false for fewer than `least`.
bool take_digits(const std::string& s, size_t* at, size_t least, size_t most, std::string* out) {
  size_t end = *at;
  while (end < s.size() && end - *at < most && digit(s[end])) ++end;
  if (end - *at < least) return false;
  *out = s.substr(*at, end - *at);
  *at = end;
  return true;
}

double clock_of(const std::string& h, const std::string& m, const std::string& s, const std::string& fraction) {
  double v = std::atof(h.c_str()) * 3600 + std::atof(m.c_str()) * 60 + std::atof(s.c_str());
  if (!fraction.empty()) v += std::atof(fraction.c_str()) / std::pow(10, (double)fraction.size());
  return v;
}

void take_fraction(const std::string& s, size_t* at, const char* marks, std::string* out) {
  if (*at >= s.size() || !std::strchr(marks, s[*at])) return;
  size_t from = *at + 1;
  if (take_digits(s, &from, 1, 3, out)) *at = from;
}

// mm:ss.xx at `*at`.
bool lrc_time(const std::string& s, size_t* at, double* time) {
  std::string m, sec, fraction;
  size_t i = *at;
  if (!take_digits(s, &i, 1, 9, &m) || i >= s.size() || s[i++] != ':' || !take_digits(s, &i, 1, 2, &sec)) return false;
  take_fraction(s, &i, ".:", &fraction);
  *at = i;
  *time = clock_of("", m, sec, fraction);
  return true;
}

// The first [hh:]mm:ss.xxx in `s`; `*whole_of_it`: there is nothing else.
bool cue_time(const std::string& s, double* time, bool* whole_of_it = nullptr) {
  for (size_t from = 0; from < s.size(); ++from) {
    if (!digit(s[from])) continue;
    for (int hours = 1; hours >= 0; --hours) {
      std::string h, m, sec, fraction;
      size_t i = from;
      if (hours && (!take_digits(s, &i, 1, 9, &h) || i >= s.size() || s[i++] != ':')) continue;
      if (!take_digits(s, &i, 1, 2, &m) || i >= s.size() || s[i++] != ':' || !take_digits(s, &i, 2, 2, &sec)) continue;
      take_fraction(s, &i, ".,", &fraction);
      if (whole_of_it) *whole_of_it = !from && i == s.size();
      *time = clock_of(h, m, sec, fraction);
      return true;
    }
  }
  return false;
}

void add_line(LyricTrack* track, double start, double end, const std::string& body, std::function<bool(const std::string&, double*)> word_time) {
  LyricLine line;
  line.start = start;
  line.end = end;
  line.order = (int)track->lines.size();
  line.alignment = line.style.alignment;
  line.margin_l = line.style.margin_l;
  line.margin_r = line.style.margin_r;
  line.margin_v = line.style.margin_v;
  Options options;
  options.markup = true;
  options.word_time = std::move(word_time);
  Reader(line, options).read(body);
  if (!line.spans.empty()) track->lines.push_back(line);
}

void read_lrc(const std::string& text, LyricTrack* track) {
  struct Entry { double time, first; std::string text; };
  std::vector<Entry> entries;
  double offset = 0;
  for (const std::string& raw : split(text, '\n')) {
    std::string line = trim(raw);
    if (lower(line.substr(0, 8)) == "[offset:") {
      const size_t close = line.find(']');
      int ms;
      if (close != std::string::npos && whole(line.substr(8, close - 8), &ms)) {
        offset = ms / 1000.0;
        continue;
      }
    }
    std::vector<double> times;
    for (;;) {
      size_t at = 1;
      double time;
      if (line.empty() || line[0] != '[' || !lrc_time(line, &at, &time) || at >= line.size() || line[at] != ']') break;
      times.push_back(time);
      line.erase(0, at + 1);
    }
    for (double time : times) entries.push_back({time, times[0], line});
  }
  std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.time < b.time; });
  for (size_t i = 0; i < entries.size(); ++i) {
    const Entry& e = entries[i];
    if (trim(e.text).empty()) continue;
    double end = FOREVER;
    for (size_t j = i + 1; j < entries.size() && end == FOREVER; ++j)
      if (entries[j].time > e.time) end = entries[j].time - offset;
    std::string body;  // an inline [mm:ss.xx] is a word time too
    for (size_t k = 0; k < e.text.size(); ++k) {
      size_t at = k + 1;
      double time;
      if (e.text[k] == '[' && lrc_time(e.text, &at, &time) && at < e.text.size() && e.text[at] == ']') {
        body += "<" + e.text.substr(k + 1, at - k - 1) + ">";
        k = at;
      } else {
        body += e.text[k];
      }
    }
    // A repeated line's word times are written for its first time.
    const double shift = e.time - e.first - offset;
    add_line(track, e.time - offset, end, body, [shift](const std::string& tag, double* time) {
      size_t at = 0;
      if (!lrc_time(tag, &at, time) || at != tag.size()) return false;
      *time += shift;
      return true;
    });
  }
}

void read_cues(const std::string& text, bool vtt, LyricTrack* track) {
  std::vector<std::vector<std::string>> blocks(1);
  for (const std::string& line : split(text, '\n')) {
    if (line.find_first_not_of(" \t") == std::string::npos) blocks.emplace_back();
    else blocks.back().push_back(line);
  }
  for (const auto& block : blocks) {
    if (block.empty()) continue;
    const std::string head = trim_start(block[0]);
    if (vtt && (!head.compare(0, 6, "WEBVTT") || !head.compare(0, 4, "NOTE") || !head.compare(0, 5, "STYLE") || !head.compare(0, 6, "REGION"))) continue;
    size_t timing = 0;
    while (timing < block.size() && block[timing].find("-->") == std::string::npos) ++timing;
    if (timing == block.size()) continue;
    const std::string& times = block[timing];
    const size_t arrow = times.find("-->"), second = times.find("-->", arrow + 3);
    double from, to;
    if (!cue_time(times.substr(0, arrow), &from) || !cue_time(times.substr(arrow + 3, second == std::string::npos ? second : second - arrow - 3), &to) || to <= from) continue;
    std::string body;
    for (size_t i = timing + 1; i < block.size(); ++i) body += (i > timing + 1 ? "\n" : "") + block[i];
    std::function<bool(const std::string&, double*)> word;
    if (vtt) word = [](const std::string& tag, double* time) {
      bool all = false;
      return cue_time(tag, time, &all) && all;
    };
    add_line(track, from, to, body, word);
  }
}

// ---------------------------------------------------------------- ASS, SSA
bool ass_time(const std::string& text, double* out) {
  const std::vector<std::string> parts = split(text, ':');
  int h, m;
  float s;
  if (parts.size() != 3 || !whole(parts[0], &h) || !whole(parts[1], &m) || !number(parts[2], &s)) return false;
  *out = h * 3600 + m * 60 + std::strtod(trim(parts[2]).c_str(), nullptr);
  return true;
}

std::vector<std::string> fields(const std::string& row) {
  std::vector<std::string> out = split(row, ',');
  for (std::string& f : out) f = lower(trim(f));
  return out;
}

float number_or(const std::string& s, float fallback) {
  float v;
  return number(s, &v) ? v : fallback;
}

std::string bare_name(const std::string& name) {
  const std::string s = trim(name);
  const size_t from = s.find_first_not_of('*');
  return from == std::string::npos ? "" : s.substr(from);
}

LyricStyle read_style(const std::vector<std::string>& values, const std::vector<std::string>& format, const LyricStyle& fallback, bool ssa) {
  LyricStyle s = fallback;
  for (size_t i = 0; i < format.size() && i < values.size(); ++i) {
    const std::string v = trim(values[i]), &f = format[i];
    if (f == "name") s.name = bare_name(v);
    else if (f == "fontsize") s.size = number_or(v, s.size);
    else if (f == "primarycolour") s.primary = style_color(v, s.primary);
    else if (f == "secondarycolour") s.secondary = style_color(v, s.secondary);
    else if (f == "outlinecolour" || f == "tertiarycolour") s.outline = style_color(v, s.outline);
    else if (f == "backcolour") s.back = style_color(v, s.back);
    else if (f == "italic") s.italic = number_or(v, 0) != 0;
    else if (f == "underline") s.underline = number_or(v, 0) != 0;
    else if (f == "strikeout") s.strike = number_or(v, 0) != 0;
    else if (f == "scalex") s.scale_x = number_or(v, 100);
    else if (f == "scaley") s.scale_y = number_or(v, 100);
    else if (f == "spacing") s.spacing = number_or(v, 0);
    else if (f == "borderstyle") s.border_style = (int)number_or(v, 1);
    else if (f == "outline") s.outline_width = std::max(0.0f, number_or(v, s.outline_width));
    else if (f == "shadow") s.shadow = std::max(0.0f, number_or(v, s.shadow));
    else if (f == "alignment") {
      const int a = (int)number_or(v, 2);
      s.alignment = ssa ? legacy_alignment(a) : a;
      if (s.alignment < 1 || s.alignment > 9) s.alignment = 2;
    }
    else if (f == "marginl") s.margin_l = number_or(v, s.margin_l);
    else if (f == "marginr") s.margin_r = number_or(v, s.margin_r);
    else if (f == "marginv") s.margin_v = number_or(v, s.margin_v);
  }
  return s;
}

void read_ass(const std::string& text, LyricTrack* track) {
  std::map<std::string, std::string> info;
  std::vector<std::string> style_rows, events;
  std::vector<std::string> style_format = fields(
      "Name,Fontname,Fontsize,PrimaryColour,SecondaryColour,OutlineColour,BackColour,Bold,Italic,Underline,StrikeOut,"
      "ScaleX,ScaleY,Spacing,Angle,BorderStyle,Outline,Shadow,Alignment,MarginL,MarginR,MarginV,Encoding");
  std::vector<std::string> event_format = fields("Layer,Start,End,Style,Name,MarginL,MarginR,MarginV,Effect,Text");
  std::string section;
  bool ssa = false;
  for (const std::string& raw : split(text, '\n')) {
    const std::string line = trim(raw);
    if (line.empty() || line[0] == ';') continue;
    if (line[0] == '[' && line.back() == ']') {
      section = lower(line);
      continue;
    }
    const size_t colon = line.find(':');
    if (colon == std::string::npos) continue;
    const std::string key = lower(trim(line.substr(0, colon))), value = trim_start(line.substr(colon + 1));
    if (section == "[script info]") {
      info[key] = trim(value);
    } else if (section == "[v4+ styles]" || section == "[v4 styles]" || section == "[v4 styles+]") {
      ssa |= section == "[v4 styles]";
      if (key == "format") style_format = fields(value);
      else if (key == "style") style_rows.push_back(value);
    } else if (section == "[events]") {
      if (key == "format") event_format = fields(value);
      else if (key == "dialogue") events.push_back(value);
    }
  }

  auto resolution = [&](const char* key) { return std::max(0.0f, number_or(info[key], 0)); };
  float x = resolution("playresx"), y = resolution("playresy");
  if (x == 0 && y == 0) x = 384, y = 288;
  else if (y == 0) y = x == 1280 ? 1024 : x * 3 / 4;
  else if (x == 0) x = y == 1024 ? 1280 : y * 4 / 3;
  track->width = x;
  track->height = y;
  track->scaled_border = lower(info["scaledborderandshadow"]) != "no";
  int wrap_style = 0;
  if (!whole(info["wrapstyle"], &wrap_style)) wrap_style = 0;

  // Without a style the lines take ASS's own: 20 on 384 x 288.
  const float unit = track->height / 288;
  LyricStyle fallback;
  fallback.size = 20 * unit;
  fallback.outline_width = fallback.shadow = 2 * unit;
  fallback.margin_l = fallback.margin_r = fallback.margin_v = 10 * unit;
  fallback.secondary = rgba(255, 0, 0, 255);
  fallback.outline = fallback.back = rgba(0, 0, 0, 255);
  std::vector<LyricStyle> styles;
  auto named = [&](const std::string& name) -> LyricStyle* {
    for (LyricStyle& s : styles) if (lower(s.name) == lower(bare_name(name))) return &s;
    return nullptr;
  };
  for (const std::string& row : style_rows) {
    const LyricStyle s = read_style(split(row, ',', std::max<size_t>(1, style_format.size())), style_format, fallback, ssa);
    if (LyricStyle* known = named(s.name)) *known = s;
    else styles.push_back(s);
  }
  for (const std::string& row : events) {
    const std::vector<std::string> values = split(row, ',', std::max<size_t>(1, event_format.size()));
    auto field = [&](const char* name) -> const std::string* {
      const size_t i = (size_t)(std::find(event_format.begin(), event_format.end(), name) - event_format.begin());
      return i < event_format.size() && i < values.size() ? &values[i] : nullptr;
    };
    auto value = [&](const char* name) { const std::string* v = field(name); return v ? trim(*v) : std::string(); };
    LyricLine line;
    if (!ass_time(value("start"), &line.start) || !ass_time(value("end"), &line.end) || line.end <= line.start) continue;
    const LyricStyle* style = named(field("style") ? value("style") : "Default");
    if (!style) style = named("Default");
    line.style = style ? *style : styles.empty() ? fallback : styles[0];
    line.order = (int)track->lines.size();
    if (!whole(value("layer"), &line.layer)) line.layer = 0;
    line.alignment = line.style.alignment;
    auto margin = [&](const char* name, float own) { const float m = number_or(value(name), 0); return m != 0 ? m : own; };
    line.margin_l = margin("marginl", line.style.margin_l);
    line.margin_r = margin("marginr", line.style.margin_r);
    line.margin_v = margin("marginv", line.style.margin_v);
    line.no_wrap = wrap_style == 2;
    Options options;
    options.wrap_style = wrap_style;
    options.named = named;
    Reader(line, options).read(field("text") ? *field("text") : "");
    if (!line.spans.empty()) track->lines.push_back(line);
  }
}

int lerp(int a, int b, double f) { return (int)std::nearbyint(a + (b - a) * std::max(0.0, std::min(1.0, f))); }

}  // namespace

float LyricLine::opacity(double time) const {
  const double t = time - start, length = end - start;
  if (fades) {
    const int* a = fade_alphas;
    const double* at = fade_times;
    const int now = t < at[0] ? a[0] : t < at[1] ? lerp(a[0], a[1], (t - at[0]) / (at[1] - at[0]))
                    : t < at[2] ? a[1] : t < at[3] ? lerp(a[1], a[2], (t - at[2]) / (at[3] - at[2])) : a[2];
    return 1 - (float)std::max(0, std::min(255, now)) / 255;
  }
  double o = 1;
  if (fade_in > 0 && t < fade_in) o = t / fade_in;
  if (fade_out > 0 && length - t < fade_out) o = std::min(o, (length - t) / fade_out);
  return (float)std::max(0.0, std::min(1.0, o));
}

LyricPoint LyricLine::position(double time) const {
  if (!moves) return at;
  const double t = time - start, to = move_end > move_start ? move_end : end - start;
  const float f = to > move_start ? (float)std::max(0.0, std::min(1.0, (t - move_start) / (to - move_start))) : 1;
  return {at.x + (move_to.x - at.x) * f, at.y + (move_to.y - at.y) * f};
}

bool lyric_read(const std::string& raw, const std::string& extension, LyricTrack* out) {
  std::string text;
  for (size_t i = 0; i < raw.size(); ++i) {
    if (raw[i] != '\r') text += raw[i];
    else if (i + 1 >= raw.size() || raw[i + 1] != '\n') text += '\n';
  }
  while (!text.compare(0, 3, "\xEF\xBB\xBF")) text.erase(0, 3);
  *out = LyricTrack();
  const std::string e = lower(extension);
  if (e == ".lrc") read_lrc(text, out);
  else if (e == ".srt" || e == ".vtt") read_cues(text, e == ".vtt", out);
  else if (e == ".ass" || e == ".ssa") read_ass(text, out);
  else return false;
  return true;
}

LyricTrack lyric_merge(std::vector<LyricTrack> tracks) {
  if (tracks.empty()) return LyricTrack();
  LyricTrack all = std::move(tracks[0]);
  int order = 0;
  for (LyricLine& line : all.lines) line.order = order++;
  for (size_t i = 1; i < tracks.size(); ++i) {
    const float sx = all.width / tracks[i].width, sy = all.height / tracks[i].height;
    for (LyricLine& line : tracks[i].lines) {
      LyricStyle& s = line.style;
      s.size *= sy, s.outline_width *= sy, s.shadow *= sy, s.spacing *= sx;
      line.margin_l *= sx, line.margin_r *= sx, line.margin_v *= sy;
      line.at.x *= sx, line.at.y *= sy, line.move_to.x *= sx, line.move_to.y *= sy;
      for (LyricSpan& span : line.spans) span.size *= sy, span.spacing *= sx;
      line.order = order++;
      all.lines.push_back(std::move(line));
    }
  }
  return all;
}
