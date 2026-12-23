// A song's lyrics as the files it names have them (LyricTrack, LyricFile, LyricAss, LyricText): LRC, SRT,
// WebVTT and ASS/SSA. Times count from the audio's start. Colours are OTPV_RGBA's.
#ifndef OTPV_LYRIC_TRACK_H
#define OTPV_LYRIC_TRACK_H

#include <cstdint>
#include <string>
#include <vector>

enum class Karaoke { NONE, FILL, SWEEP, OUTLINE };

// Sizes and margins are in the track's own pixels.
struct LyricStyle {
  std::string name = "Default";
  float size = 56;
  uint32_t primary = 0xFFFFFFFFu;    // the text, and a syllable once sung
  uint32_t secondary = 0xFFE6C4B0u;  // a syllable not yet sung
  uint32_t outline = 0xFFC84000u;    // the border
  uint32_t back = 0x80000000u;       // the shadow, or the box of border style 3
  bool italic = false, underline = false, strike = false;
  float scale_x = 100, scale_y = 100, spacing = 0;
  int border_style = 1;
  float outline_width = 4, shadow = 0;
  int alignment = 2;                 // as on a number pad
  float margin_l = 40, margin_r = 40, margin_v = 48;
};

struct LyricSpan {
  std::string text;  // '\n' breaks the line
  uint32_t primary = 0, secondary = 0;
  float size = 0, spacing = 0;
  bool italic = false, underline = false, strike = false;
  Karaoke karaoke = Karaoke::NONE;
  double sung_from = 0, sung_to = 0;  // seconds after the line's start
};

struct LyricPoint { float x = 0, y = 0; };

struct LyricLine {
  double start = 0, end = 0;
  int layer = 0, order = 0;
  LyricStyle style;
  int alignment = 2;
  float margin_l = 0, margin_r = 0, margin_v = 0;
  bool placed = false, moves = false;  // \pos, \move
  LyricPoint at, move_to;
  double move_start = 0, move_end = 0;
  double fade_in = 0, fade_out = 0;
  bool fades = false;                  // \fade
  int fade_alphas[3] = {};
  double fade_times[4] = {};
  bool no_wrap = false;
  std::vector<LyricSpan> spans;

  bool shown(double time) const { return time >= start && time < end; }
  float opacity(double time) const;
  LyricPoint position(double time) const;
};

struct LyricTrack {
  float width = 1920, height = 1080;
  bool scaled_border = true;
  std::vector<LyricLine> lines;
};

// False for an extension (".lrc") that is not a lyric file's. `text` is UTF-8.
bool lyric_read(const std::string& text, const std::string& extension, LyricTrack* out);
// Several files on the first one's canvas.
LyricTrack lyric_merge(std::vector<LyricTrack> tracks);

#endif  // OTPV_LYRIC_TRACK_H
