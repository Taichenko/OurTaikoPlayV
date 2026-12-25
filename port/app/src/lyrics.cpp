#include "lyrics.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>

#include "charset.h"
#include "lyric_track.h"

extern "C" {
#include "draw.h"
#include "text.h"
#include "ui_font.h"
}

namespace {

// HanRounded SDF.asset in ems (its points are 64): UiFonts.Subtitles.
const float ASCENT = 1.16f, DESCENT = 0.288f, UNDERLINE = -0.15f, STRIKE = 0.24375f, THICK = 0.05f;
const float SLANT = 0.35f, HALF_CAPITAL = 0.375f;  // an italic turns about half the capitals' height
const float AHEAD_SEC = 3;                         // a line's characters are made from then on

struct Letter {
  uint32_t c = 0;
  int face = 0, span = 0;
  float x = 0, base = 0, size = 0;  // design pixels from the row's top left
  float left = 0, right = 0;        // of its quad in the font's mesh; the same for a blank
  float advance = 0, spacing = 0;
};
struct Rule { float x0, x1, y, thick; };
struct Extent { float from = INFINITY, to = -INFINITY; };
struct Look { int sung, unsung, shadow; };

struct Row {
  const LyricLine* line = nullptr;
  std::vector<Letter> letters;
  std::vector<Rule> rules;
  std::vector<Extent> sweeps;   // by span
  std::vector<Look> looks;
  float width = 0, height = 0, stretch = 1;
  float border = 0, shadow = 0;  // design pixels
  float box[4] = {};             // left, top, right, bottom of the text
  float box_pad = 0;
  bool boxed = false, there = false;
};

uint32_t next_char(const std::string& s, size_t* at) {
  const unsigned char b = (unsigned char)s[(*at)++];
  int more = b < 0xC0 ? 0 : b < 0xE0 ? 1 : b < 0xF0 ? 2 : 3;
  uint32_t c = more ? b & (0x3Fu >> more) : b;
  for (; more && *at < s.size(); --more) c = c << 6 | ((unsigned char)s[(*at)++] & 0x3Fu);
  return c;
}

bool has(const char32_t* set, uint32_t c) {
  for (; *set; ++set) if (*set == c) return true;
  return false;
}

// TMP's LineBreaking Leading and Following Characters.txt.
const char32_t* const NOT_LAST = U"([｛〔〈《「『【〘〖〝‘“｟«$—…‥〳〴〵\\［（{£¥\"々〇＄￥￦ #";
const char32_t* const NOT_FIRST =
    U")]｝〕〉》」』】〙〗〟’”｠»ヽヾーァィゥェォッャュョヮヵヶぁぃぅぇぉっゃゅょゎゕゖㇰㇱㇲㇳㇴㇵㇶㇷㇸㇹㇺㇻㇼㇽㇾㇿ々〻‐゠–〜?!‼⁇⁈⁉・、%,.:;。！？］）：；＝}¢°\"†‡℃〆％，．";  // lang: keep

bool blank(uint32_t c) { return c <= ' ' || c == 0xA0 || c == 0x3000 || (c >= 0x2000 && c <= 0x200B); }

bool ideograph(uint32_t c) {
  return (c > 0x1100 && c < 0x11FF) || (c > 0xA960 && c < 0xA97F) || (c > 0xAC00 && c < 0xD7FF) || (c > 0x2E80 && c < 0x9FFF) ||
         (c > 0xF900 && c < 0xFAFF) || (c > 0xFE30 && c < 0xFE4F) || (c > 0xFF00 && c < 0xFFEF) || c >= 0x20000;
}

// Whether a line may end behind `c`.
bool breaks(uint32_t c, uint32_t next) {
  if ((blank(c) && c != 0xA0 && c != 0x2007) || c == '-' || c == 0xAD) return true;
  return ideograph(c) && !has(NOT_LAST, c) && !has(NOT_FIRST, next);
}

}  // namespace

// From where to where a character's ink goes, by its face: read from all over the font, so not while the song plays.
typedef std::map<std::pair<int, uint32_t>, std::array<float, 2>> Inks;

struct Lyrics {
  LyricTrack track;
  Inks inks;
  std::map<const LyricLine*, std::unique_ptr<Row>> rows;
  std::vector<const LyricLine*> shown;
};

namespace {

int face_of(uint32_t c) {
  return ui_font_has(GFX_FONT_UI, c) ? GFX_FONT_UI : ui_font_has(GFX_FONT_TITLE, c) ? GFX_FONT_TITLE : ui_font_has(GFX_FONT_ZH, c) ? GFX_FONT_ZH : GFX_FONT_UI;
}

#define INK_READER 2  // of gfx_glyph's, for whoever loads

Inks inks_of(const LyricTrack& track) {
  Inks inks;
  for (const LyricLine& line : track.lines)
    for (const LyricSpan& span : line.spans)
      for (size_t at = 0; at < span.text.size();) {
        const uint32_t c = next_char(span.text, &at);
        const auto key = std::make_pair(face_of(c), c);
        float ink[2];
        if (!blank(c) && !inks.count(key) && gfx_glyph_ink(INK_READER, key.first, c, ink)) inks[key] = {ink[0], ink[1]};
      }
  gfx_glyph_done(INK_READER);
  return inks;
}

// LyricsView.Take. The canvas is stretched onto 1920x1080.
std::unique_ptr<Row> set_up(const LyricTrack& track, const Inks& inks, const LyricLine& line) {
  const float sx = 1920 / track.width, sy = 1080 / track.height;
  auto row = std::make_unique<Row>();
  row->line = &line;
  const LyricStyle& style = line.style;
  const float k = track.scaled_border ? sy : 1;
  row->boxed = style.border_style == 3;
  row->stretch = style.scale_y > 0 ? style.scale_x / style.scale_y : 1;
  row->box_pad = style.outline_width * k;
  if (!row->boxed) row->border = style.outline_width * k, row->shadow = style.shadow * k;
  // The outline's width stops at half of the field's gradient, 33 of the atlas' 64 pixels to the em, and the
  // field reaches 64/33 as far as its gradient says.
  const float whole_size = style.size * sy;
  const float quad_border = std::min(row->border, whole_size * 0.25f);
  row->border = std::min(row->border * 64 / 33, whole_size * 0.485f);
  const float pad = (row->border > 0 || row->shadow > 0 ? std::max(2 * quad_border, quad_border + row->shadow) : 0) + 1.25f / 64 * whole_size;

  for (size_t s = 0; s < line.spans.size(); ++s) {
    const LyricSpan& span = line.spans[s];
    const float px = row->border / 2;
    row->looks.push_back({text_look(span.primary | 0xFF000000u, style.outline, px), text_look(span.secondary | 0xFF000000u, style.outline, px),
                          row->shadow > 0 ? text_look(style.back, style.back, px) : 0});
    for (size_t at = 0; at < span.text.size();) {
      Letter l;
      l.c = next_char(span.text, &at);
      l.span = (int)s;
      l.size = span.size * sy;
      l.spacing = span.spacing * sx;
      l.face = face_of(l.c);
      l.advance = l.c == '\n' ? 0 : text_advance(l.face, l.c) * l.size;
      row->letters.push_back(l);
    }
  }

  std::vector<Letter>& all = row->letters;
  const bool wraps = !line.no_wrap && !line.placed;
  const float room = wraps ? std::max(1.0f, (track.width - line.margin_l - line.margin_r) * sx) : INFINITY;
  struct Part { size_t from, to; float width; };
  std::vector<Part> parts;
  for (size_t from = 0; from < all.size();) {
    float x = 0;
    size_t to = from, may_end = from;
    for (; to < all.size(); ++to) {
      const Letter& l = all[to];
      if (l.c == '\n') { ++to; break; }
      if (!blank(l.c) && x + l.advance > room && to > from) {
        if (may_end > from) to = may_end;
        break;
      }
      x += l.advance + l.spacing;
      if (breaks(l.c, to + 1 < all.size() ? all[to + 1].c : 0)) may_end = to + 1;
    }
    Part part = {from, to, 0};
    x = 0;
    for (size_t i = from; i < to; ++i) {
      all[i].x = x;
      if (!blank(all[i].c)) part.width = x + all[i].advance;
      x += all[i].advance + all[i].spacing;
    }
    parts.push_back(part);
    from = to;
  }
  row->width = wraps ? room : 0;
  if (!wraps) for (const Part& part : parts) row->width = std::max(row->width, part.width);

  const int h = (line.alignment - 1) % 3;
  float top = 0;
  row->box[0] = INFINITY, row->box[1] = INFINITY, row->box[2] = row->box[3] = -INFINITY;
  for (const Part& part : parts) {
    float size = 0;
    for (size_t i = part.from; i < part.to; ++i) size = std::max(size, all[i].size);
    const float base = top + ASCENT * size, left = (row->width - part.width) * (float)h / 2;
    for (size_t i = part.from; i < part.to; ++i) {
      Letter& l = all[i];
      l.x += left;
      l.base = base;
      l.left = l.right = l.x;
      if (blank(l.c)) continue;
      const auto ink = inks.find({l.face, l.c});
      if (ink != inks.end()) l.left = l.x + ink->second[0] * l.size - pad, l.right = l.x + ink->second[1] * l.size + pad;
      row->box[0] = std::min(row->box[0], l.x);
      row->box[1] = std::min(row->box[1], base - ASCENT * l.size);
      row->box[2] = std::max(row->box[2], l.x + l.advance);
      row->box[3] = std::max(row->box[3], base + DESCENT * l.size);
    }
    // A rule goes on over the blanks between what it is under, and is the largest one's.
    for (int strike = 0; strike < 2; ++strike) {
      Rule rule = {};
      float largest = 0;
      auto end = [&] {
        if (largest > 0) row->rules.push_back({rule.x0, rule.x1, base - (strike ? STRIKE : UNDERLINE) * largest, THICK * largest});
        largest = 0;
      };
      for (size_t i = part.from; i < part.to; ++i) {
        const Letter& l = all[i];
        const LyricSpan& span = line.spans[(size_t)l.span];
        if (!(strike ? span.strike : span.underline)) { end(); continue; }
        if (blank(l.c)) continue;
        if (!(largest > 0)) rule.x0 = l.x;
        rule.x1 = l.x + l.advance;
        largest = std::max(largest, l.size);
      }
      end();
    }
    top = base + DESCENT * size;
  }
  row->height = top;

  // The spans of one sweep share its extent.
  row->sweeps.resize(line.spans.size());
  for (const Letter& l : all) {
    if (!(l.right > l.left)) continue;
    Extent& e = row->sweeps[(size_t)l.span];
    e.from = std::min(e.from, l.left);
    e.to = std::max(e.to, l.right);
  }
  for (size_t s = 0; s < line.spans.size();) {
    const LyricSpan& first = line.spans[s];
    size_t to = s;
    Extent e;
    for (; to < line.spans.size(); ++to) {
      const LyricSpan& span = line.spans[to];
      if (to > s && (first.karaoke != Karaoke::SWEEP || span.karaoke != first.karaoke || span.sung_from != first.sung_from || span.sung_to != first.sung_to)) break;
      e.from = std::min(e.from, row->sweeps[to].from);
      e.to = std::max(e.to, row->sweeps[to].to);
    }
    for (; s < to; ++s) row->sweeps[s] = e;
  }
  return row;
}

Row& row_of(Lyrics* l, const LyricLine* line) {
  std::unique_ptr<Row>& row = l->rows[line];
  if (!row) row = set_up(l->track, l->inks, *line);
  return *row;
}

bool drawn_before(const LyricLine* a, const LyricLine* b) { return a->layer != b->layer ? a->layer < b->layer : a->order < b->order; }

// LyricsView.Place: the top left of each line's row, for `lines` in the order they are given.
std::vector<LyricPoint> place(Lyrics* l, const std::vector<const LyricLine*>& lines, double time) {
  const LyricTrack& track = l->track;
  const float sx = 1920 / track.width, sy = 1080 / track.height;
  std::vector<size_t> order(lines.size());
  for (size_t i = 0; i < order.size(); ++i) order[i] = i;
  std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
    return lines[a]->start != lines[b]->start ? lines[a]->start < lines[b]->start : lines[a]->order < lines[b]->order;
  });
  std::vector<LyricPoint> out(lines.size());
  float taken[10] = {};
  for (size_t i : order) {
    const LyricLine& line = *lines[i];
    const Row& row = row_of(l, &line);
    const int h = (line.alignment - 1) % 3, v = (line.alignment - 1) / 3;
    LyricPoint at;
    if (line.placed) {
      at = line.position(time);
      at.x *= sx;
      at.y *= sy;
    } else {
      float& below = taken[line.alignment];
      at.x = (h == 0 ? line.margin_l : h == 1 ? (line.margin_l + track.width - line.margin_r) / 2 : track.width - line.margin_r) * sx;
      at.y = v == 0 ? (track.height - line.margin_v) * sy - below : v == 1 ? 540 : line.margin_v * sy + below;
      if (v != 1) below += row.height;
    }
    out[i] = {at.x - row.width * row.stretch * (float)h / 2, at.y - row.height * (float)(2 - v) / 2};
  }
  return out;
}

TextPut put_of(const Row& row, const Letter& l, LyricPoint at, int look) {
  TextPut t = {};
  t.face = l.face;
  t.look = look;
  t.moving = row.line->moves;
  t.c = l.c;
  t.px = l.size / 2;
  t.x = DSX(at.x + l.x * row.stretch);
  t.base = DSY(at.y + l.base);
  t.alpha = 1;
  t.stretch = row.stretch;
  if (row.line->spans[(size_t)l.span].italic) {
    t.slant = SLANT * row.stretch;
    t.lean = t.slant * HALF_CAPITAL * t.px;
  }
  return t;
}

// How much of the letter is in its sung colour at its left and right.
void sung(const Row& row, const Letter& l, double t, float* left, float* right) {
  const LyricSpan& span = row.line->spans[(size_t)l.span];
  const Extent& e = row.sweeps[(size_t)l.span];
  *left = *right = 1;
  if (span.karaoke == Karaoke::NONE) return;
  if (span.karaoke != Karaoke::SWEEP) {
    *left = *right = t >= span.sung_from;
    return;
  }
  if (t >= span.sung_to) return;
  if (t < span.sung_from) *left = *right = 0;
  else if (e.to > e.from) {
    const float edge = e.from + (e.to - e.from) * (float)((t - span.sung_from) / (span.sung_to - span.sung_from));
    *left = l.left <= edge;
    *right = l.right <= edge;
  }
}

void draw_row(const Row& row, LyricPoint at, double time) {
  const LyricLine& line = *row.line;
  const float opacity = line.opacity(time);
  const double t = time - line.start;
  if (opacity <= 0) return;
  if (row.boxed && row.box[2] > row.box[0]) {
    const float pad = row.box_pad, x0 = row.box[0], x1 = row.box[2];
    gfx_rect(DSX(at.x + (x0 - pad) * row.stretch), DSY(at.y + row.box[1] - pad), DSW((x1 - x0 + 2 * pad) * row.stretch),
             DSH(row.box[3] - row.box[1] + 2 * pad), with_alpha(line.style.outline, opacity));
  }
  for (const Letter& l : row.letters) {
    if (!(l.right > l.left)) continue;
    const LyricSpan& span = line.spans[(size_t)l.span];
    const Look& look = row.looks[(size_t)l.span];
    float from, to;
    sung(row, l, t, &from, &to);
    const float clear[2] = {(float)(span.secondary >> 24) / 255 * opacity, (float)(span.primary >> 24) / 255 * opacity};
    if (look.shadow) {
      TextPut p = put_of(row, l, at, look.shadow);
      p.x += DSW(row.shadow * row.stretch);
      p.base += DSH(row.shadow);
      p.alpha = from == to ? clear[from > 0] : (clear[0] + clear[1]) / 2;
      text_put(&p);
    }
    TextPut p = put_of(row, l, at, from > 0 ? look.sung : look.unsung);
    p.alpha = clear[from > 0];
    if (from == to) {
      text_put(&p);
      continue;
    }
    // The sweep's edge is inside the letter: from one colour to the other across its quad.
    const int STRIPS = 8;
    const float x0 = DSX(at.x + l.left * row.stretch), step = DSW((l.right - l.left) * row.stretch) / STRIPS;
    for (int i = 0; i < STRIPS; ++i) {
      const float over = ((float)i + 0.5f) / STRIPS, a = clear[1] * (1 - over), b = clear[0] * over;
      p.from = i ? x0 + step * (float)i : -1e6f;
      p.to = i < STRIPS - 1 ? x0 + step * (float)(i + 1) : 1e6f;
      p.look = look.unsung;
      p.alpha = b / (1 - a > 1e-3f ? 1 - a : 1);
      text_put(&p);
      p.look = look.sung;
      p.alpha = a;
      text_put(&p);
    }
  }
  text_put_end();
  // Rules are no characters: they stay white, at full strength (LyricsView.Colour).
  for (int inside = 0; inside < 2; ++inside)
    for (const Rule& r : row.rules) {
      const float b = inside ? 0 : row.border;
      if (!inside && !(b > 0)) continue;
      gfx_rect(DSX(at.x + (r.x0 - b) * row.stretch), DSY(at.y + r.y - b), DSW((r.x1 - r.x0 + 2 * b) * row.stretch), DSH(r.thick + 2 * b),
               inside ? WHITE : line.style.outline);
    }
}

std::string read_all(const std::string& path) {
  std::string out;
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) return out;
  char buffer[4096];
  size_t n;
  while ((n = std::fread(buffer, 1, sizeof buffer, f)) > 0) out.append(buffer, n);
  std::fclose(f);
  return out;
}

}  // namespace

Lyrics* lyrics_load(const char* paths) {
  std::vector<LyricTrack> tracks;
  const std::string all = paths ? paths : "";
  for (size_t at = 0; at < all.size();) {
    const size_t end = std::min(all.find('\n', at), all.size());
    const std::string path = all.substr(at, end - at);
    at = end + 1;
    const size_t dot = path.rfind('.');
    LyricTrack track;
    if (dot != std::string::npos && lyric_read(text_as_utf8(read_all(path)), path.substr(dot), &track) && !track.lines.empty()) tracks.push_back(std::move(track));
  }
  if (tracks.empty()) return nullptr;
  auto* l = new Lyrics;
  l->track = lyric_merge(std::move(tracks));
  l->inks = inks_of(l->track);
  return l;
}

void lyrics_free(Lyrics* l) { delete l; }

void lyrics_draw(Lyrics* l, double seconds) {
  if (!l) return;
  l->shown.clear();
  const LyricLine* next = nullptr;
  for (const LyricLine& line : l->track.lines) {
    if (line.shown(seconds)) l->shown.push_back(&line);
    else if (line.start > seconds && line.start < seconds + AHEAD_SEC) {
      const auto known = l->rows.find(&line);
      if ((known == l->rows.end() || !known->second->there) && (!next || line.start < next->start)) next = &line;
    }
  }
  for (auto it = l->rows.begin(); it != l->rows.end();) {
    const LyricLine& line = *it->first;
    if (line.shown(seconds) || (line.start > seconds && line.start < seconds + AHEAD_SEC)) ++it;
    else it = l->rows.erase(it);
  }
  std::stable_sort(l->shown.begin(), l->shown.end(), drawn_before);
  const std::vector<LyricPoint> at = place(l, l->shown, seconds);
  for (size_t i = 0; i < l->shown.size(); ++i) draw_row(row_of(l, l->shown[i]), at[i], seconds);
  if (!next) return;

  // One line a frame: the characters of the next one, for where it will be when it starts.
  std::vector<const LyricLine*> then;
  for (const LyricLine& line : l->track.lines) if (line.shown(next->start)) then.push_back(&line);
  const std::vector<LyricPoint> places = place(l, then, next->start);
  const LyricPoint there = places[(size_t)(std::find(then.begin(), then.end(), next) - then.begin())];
  Row& row = row_of(l, next);
  row.there = true;
  for (const Letter& letter : row.letters) {
    if (!(letter.right > letter.left)) continue;
    const Look& look = row.looks[(size_t)letter.span];
    const bool sings = next->spans[(size_t)letter.span].karaoke != Karaoke::NONE;
    const int wanted[3] = {look.sung, sings ? look.unsung : 0, look.shadow};
    for (int k = 0; k < 3; ++k) {
      if (!wanted[k]) continue;
      TextPut p = put_of(row, letter, there, wanted[k]);
      if (k == 2) p.x += DSW(row.shadow * row.stretch), p.base += DSH(row.shadow);
      if (!text_put_ahead(&p)) row.there = false;
    }
  }
}
