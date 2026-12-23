// The lyric files as LyricFileTests.cs has them, and pictures of LyricsView's lines.
//   lyrics_test <fonts dir> <out dir>
#include <cmath>
#include <cstdio>
#include <string>

#include "charset.h"
#include "lyric_track.h"
#include "lyrics.h"
extern "C" {
#include "gfx.h"
#include "text.h"
#include "ui_font.h"
int gfx_soft_save_png(const char* path);
void gfx_soft_clear(uint32_t color);
}

static int g_bad, g_checks;
#define CHECK(x) (++g_checks, (x) ? (void)0 : (void)(++g_bad, printf("lyrics_test.cpp:%d: %s\n", __LINE__, #x)))

static LyricTrack read(const std::string& text, const char* extension) {
  LyricTrack t;
  CHECK(lyric_read(text, extension, &t));
  return t;
}
static std::string words(const LyricLine& l) {
  std::string s;
  for (const LyricSpan& span : l.spans) s += span.text;
  return s;
}
static bool near(double a, double b) { return std::fabs(a - b) < 1e-5; }
static uint32_t rgba(uint32_t r, uint32_t g, uint32_t b, uint32_t a) { return r | g << 8 | b << 16 | a << 24; }

static const std::string SCRIPT =
    "[Script Info]\nScriptType: v4.00+\nPlayResX: 1280\nPlayResY: 720\nWrapStyle: 0\n\n"
    "[V4+ Styles]\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, "
    "ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
    "Style: Default,Arial,48,&H00FFFFFF,&H000000FF,&H00000000,&H80000000,-1,0,0,0,100,100,0,0,1,3,2,2,20,20,30,1\n"
    "Style: Top,Arial,40,&H0000FFFF,&H00FF0000,&H00202020,&H00000000,0,1,0,0,100,100,0,0,3,2,0,8,10,10,15,1\n\n"
    "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n";

static void lrc() {
  LyricTrack t = read("[ti:Song]\n[ar:Someone]\n[00:01.50]one\n[00:03.00]two\n[00:05.123]\n[00:06]three\n", ".lrc");
  CHECK(t.lines.size() == 3 && words(t.lines[0]) == "one" && words(t.lines[1]) == "two" && words(t.lines[2]) == "three");
  CHECK(near(t.lines[0].start, 1.5) && near(t.lines[0].end, 3) && near(t.lines[1].end, 5.123));
  CHECK(t.lines[2].start == 6 && std::isinf(t.lines[2].end));
  CHECK(t.lines[0].spans[0].karaoke == Karaoke::NONE && t.width == 1920 && t.height == 1080 && t.lines[0].alignment == 2);

  t = read("[offset:+500]\n[00:10.00][00:02.00]chorus\n[00:04.00]verse\n", ".lrc");
  CHECK(t.lines.size() == 3 && near(t.lines[0].start, 1.5) && near(t.lines[1].start, 3.5) && near(t.lines[2].start, 9.5) && near(t.lines[0].end, 3.5));
  CHECK(words(t.lines[0]) == "chorus" && words(t.lines[1]) == "verse");

  t = read("[00:10.00]<00:10.00>Hel<00:10.50>lo <00:11.00>world<00:12.00>\n[00:13.00]next\n", ".lrc");
  const std::vector<LyricSpan>& s = t.lines[0].spans;
  CHECK(s.size() == 3 && s[0].text == "Hel" && s[1].text == "lo " && s[2].text == "world");
  CHECK(s[0].karaoke == Karaoke::SWEEP && s[2].karaoke == Karaoke::SWEEP);
  CHECK(near(s[0].sung_from, 0) && near(s[0].sung_to, .5) && near(s[1].sung_to, 1) && near(s[2].sung_from, 1) && near(s[2].sung_to, 2));
  t = read("[00:01.00][00:05.00]a[00:01.50]b\n", ".lrc");
  for (int i = 0; i < 2; ++i) {
    CHECK(t.lines.size() == 2 && t.lines[(size_t)i].spans.size() == 2);
    CHECK(near(t.lines[(size_t)i].spans[0].sung_from, 0) && near(t.lines[(size_t)i].spans[1].sung_from, .5));
  }
}

static void cues() {
  LyricTrack t = read("1\n00:00:01,000 --> 00:00:04,500\nFirst <i>line</i>\nsecond row\n\n2\n00:00:05,000 --> 00:00:06,000\n"
                      "{\\an8}<font color=\"#FF0000\">red</font> &amp; plain\n", ".srt");
  CHECK(t.lines.size() == 2 && t.lines[0].start == 1 && t.lines[0].end == 4.5 && words(t.lines[0]) == "First line\nsecond row");
  CHECK(t.lines[0].spans.size() == 3 && !t.lines[0].spans[0].italic && t.lines[0].spans[1].italic && !t.lines[0].spans[2].italic);
  CHECK(t.lines[1].alignment == 8 && words(t.lines[1]) == "red & plain");
  CHECK(t.lines[1].spans[0].primary == rgba(255, 0, 0, 255) && t.lines[1].spans[1].primary == 0xFFFFFFFFu);

  t = read("WEBVTT\n\nNOTE a note\n\nintro\n00:01.000 --> 00:03.000 align:start\n<v Singer><c.yellow>Yo</c> ho <00:02.000>hey\n\n"
           "01:00:00.000 --> 01:00:01.000\n<b>late</b>\n", ".vtt");
  CHECK(t.lines.size() == 2 && words(t.lines[0]) == "Yo ho hey" && words(t.lines[1]) == "late" && t.lines[1].start == 3600);
  const std::vector<LyricSpan>& s = t.lines[0].spans;
  CHECK(s.size() == 3 && s[0].primary == rgba(255, 255, 0, 255));
  for (size_t i = 0; i < s.size(); ++i) CHECK(s[i].karaoke == Karaoke::SWEEP && near(s[i].sung_from, i == 2) && near(s[i].sung_to, i == 2 ? 2 : 1));
}

static void ass() {
  LyricTrack t = read(SCRIPT + "Dialogue: 0,0:00:01.00,0:00:03.50,Default,,0,0,0,,Hello, world\nComment: 0,0:00:01.00,0:00:03.50,Default,,0,0,0,,hidden\n"
                      "Dialogue: 1,0:00:02.00,0:00:04.00,Top,,40,0,0,,Up\\Nthere\\hnow\n", ".ass");
  CHECK(t.width == 1280 && t.height == 720 && t.lines.size() == 2);
  const LyricLine& hello = t.lines[0];
  CHECK(words(hello) == "Hello, world" && hello.start == 1 && hello.end == 3.5 && hello.style.size == 48);
  CHECK(hello.style.secondary == rgba(255, 0, 0, 255) && hello.style.back == rgba(0, 0, 0, 127));
  CHECK(hello.style.outline_width == 3 && hello.style.shadow == 2 && hello.alignment == 2 && hello.margin_v == 30);
  const LyricLine& up = t.lines[1];
  CHECK(words(up) == "Up\nthere\xC2\xA0now" && up.layer == 1 && up.alignment == 8 && up.margin_l == 40 && up.margin_r == 10);
  CHECK(up.style.border_style == 3 && up.spans[0].italic && up.spans[0].primary == rgba(255, 255, 0, 255));

  t = read(SCRIPT + "Dialogue: 0,0:00:10.00,0:00:14.00,Default,,0,0,0,,{\\k50}ka{\\kf100}ra{\\c&H0000FF&}o{\\K25\\ko30}ke{\\k20}!\n", ".ass");
  const std::vector<LyricSpan>& s = t.lines[0].spans;
  const char* const texts[5] = {"ka", "ra", "o", "ke", "!"};
  const Karaoke kinds[5] = {Karaoke::FILL, Karaoke::SWEEP, Karaoke::SWEEP, Karaoke::OUTLINE, Karaoke::FILL};
  const double times[5][2] = {{0, .5}, {.5, 1.5}, {.5, 1.5}, {1.75, 2.05}, {2.05, 2.25}};
  CHECK(s.size() == 5);
  for (size_t i = 0; i < 5 && s.size() == 5; ++i)
    CHECK(s[i].text == texts[i] && s[i].karaoke == kinds[i] && near(s[i].sung_from, times[i][0]) && near(s[i].sung_to, times[i][1]));
  CHECK(s[2].primary == rgba(255, 0, 0, 255));

  t = read(SCRIPT +
           "Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,{\\pos(100,200)\\an7\\fad(500,1000)\\3c&H00FF00&\\bord5}a{\\3c&H0000FF&\\bord1}b{note}\n"
           "Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,{\\move(0,0,100,50,500,1500)\\a6\\1a&H80&}m{\\p1}m 0 0 l 1 1{\\p0}\n"
           "Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,{\\fs20}small{\\r}{\\i1}{\\rTop}top\n", ".ass");
  const LyricLine& a = t.lines[0];
  CHECK(a.placed && a.at.x == 100 && a.at.y == 200 && a.alignment == 7 && words(a) == "ab");
  CHECK(a.style.outline == rgba(0, 255, 0, 255) && a.style.outline_width == 5);
  CHECK(near(a.opacity(.25), .5) && a.opacity(1) == 1 && near(a.opacity(1.5), .5));
  const LyricLine& m = t.lines[1];
  CHECK(m.alignment == 8 && m.position(.25).x == 0 && m.position(1).x == 50 && m.position(1).y == 25 && m.position(1.9).x == 100);
  CHECK(words(m) == "m" && m.spans[0].primary >> 24 == 127);
  const std::vector<LyricSpan>& r = t.lines[2].spans;
  CHECK(r.size() == 2 && r[0].text == "small" && r[0].size == 20 && !r[0].italic && r[1].text == "top" && r[1].size == 40 && r[1].italic);
  CHECK(r[1].primary == rgba(255, 255, 0, 255));

  t = read("[Script Info]\nScriptType: v4.00\n\n[V4 Styles]\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, TertiaryColour, BackColour, "
           "Bold, Italic, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, AlphaLevel, Encoding\n"
           "Style: Default,Arial,20,16777215,255,0,0,0,0,1,2,0,6,10,10,10,0,1\n\n[Events]\nFormat: Marked, Start, End, Style, Name, MarginL, MarginR, MarginV, "
           "Effect, Text\nDialogue: Marked=0,0:00:01.00,0:00:02.00,Default,,0000,0000,0000,,old\n", ".ssa");
  CHECK(t.width == 384 && t.height == 288 && t.lines.size() == 1 && t.lines[0].alignment == 8 && t.lines[0].style.primary == 0xFFFFFFFFu);
  CHECK(read("[Script Info]\nPlayResX: 1280\n", ".ass").height == 1024 && read("[Script Info]\nPlayResY: 1080\n", ".ass").width == 1440);

  t = lyric_merge({read(SCRIPT + "Dialogue: 2,0:00:01.00,0:00:05.00,Default,,0,0,0,,{\\pos(640,360)}over\nDialogue: 0,0:00:02.00,0:00:05.00,Default,,0,0,0,,under\n", ".ass"),
                   read("[00:03.00]plain\n", ".lrc")});
  CHECK(t.width == 1280 && t.lines.size() == 3 && near(t.lines[2].style.size, 56 * 720 / 1080.0) && t.lines[2].order == 2);

  LyricTrack none;
  CHECK(!lyric_read("[00:01.00]x", ".txt", &none) && read("not a subtitle", ".srt").lines.empty());
  // What is broken is left out, and nothing falls over it.
  for (const char* e : {".lrc", ".srt", ".vtt", ".ass"})
    for (const char* text : {"", "[", "[00:", "<", "{\\", "{\\k", "[00:01]{\\pos(", "[00:01]<00:0", "00:00:01,0 --> ", "[events]\nformat:\ndialogue:", "[00:01]&", "[00:01]\\"}) read(text, e);
  for (const char* tail : {"{\\", "{\\pos(}x", "{\\t(\\fs}x", "\\", "{\\fs+}{\\fs-20}x", "{\\k-5}x", "{\\r", "{\\move(1,2,3,4,5)}x", "{\\fade(1,2)}x"}) read(SCRIPT + "Dialogue: 0,0:00:01.00,0:00:02.00,,,,,,," + tail, ".ass");
}

static void charsets() {
  CHECK(text_as_utf8("\xEF\xBB\xBF\xE6\xAD\x8C") == "歌" && text_as_utf8("\xE6\xAD\x8C") == "歌");
  CHECK(text_as_utf8("\x89\xCC\x8E\x8C\xB1") == "歌詞ｱ" && text_as_utf8(std::string("\xFF\xFE\x4C\x6B", 4)) == "歌" && text_as_utf8(std::string("\xFE\xFF\x6B\x4C", 4)) == "歌");
  CHECK(text_as_utf8("\x89") == "\xEF\xBF\xBD" && text_as_utf8(std::string("\xFF\xFE\x4C", 3)).empty());
}

static void pictures(const std::string& out) {
  const std::string path = out + "/lines.ass", second = out + "/lines.lrc";
  FILE* f = fopen(path.c_str(), "wb");
  if (!f) return CHECK(!"written"), (void)0;
  const std::string script =
      "[Script Info]\nPlayResX: 1920\nPlayResY: 1080\n\n[V4+ Styles]\n"
      "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, "
      "BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
      "Style: Default,Arial,64,&H00FFFFFF,&H000000FF,&H00000000,&H80000000,0,0,0,0,100,100,0,0,1,4,3,2,40,40,60,1\n"
      "Style: Box,Arial,56,&H0000FFFF,&H000000FF,&H40602000,&H80000000,0,0,0,0,130,100,6,0,3,12,0,7,60,40,60,1\n\n"
      "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
      "Dialogue: 0,0:00:01.00,0:00:05.00,Default,,0,0,0,,{\\kf100}かなと{\\kf100}歌詞Kara{\\k100}おけ{\\k100}終\n"
      "Dialogue: 0,0:00:01.50,0:00:05.00,Default,,300,300,0,,这一行很长，要在边距之间换行：一二三四五六七八九十，一二三四五六七八九十。and some words\n"
      "Dialogue: 0,0:00:01.00,0:00:05.00,Box,,0,0,0,,Boxed 文字\\N第二行\n"
      "Dialogue: 0,0:00:01.00,0:00:05.00,Default,,0,0,0,,{\\an9\\fad(2000,0)}{\\i1}Italic{\\i0} {\\u1}under line{\\u0} {\\s1}strike{\\s0}\n"
      "Dialogue: 0,0:00:01.00,0:00:05.00,Default,,0,0,0,,{\\move(300,500,1500,560)\\an5\\bord8\\3c&H00C84000&}移动 {\\fs100}大{\\fs30}小\n";
  fwrite(script.data(), 1, script.size(), f);
  fclose(f);
  f = fopen(second.c_str(), "wb");
  fputs("[00:06.00]plain default line 默认样式 줄\n[00:06.50]<00:06.50>word <00:07.00>by <00:07.50>word<00:08.00>\n[00:09.00]\n", f);
  fclose(f);
  Lyrics* l = lyrics_load((path + "\n" + out + "/missing.lrc\n" + second).c_str());
  CHECK(l);
  CHECK(!lyrics_load((out + "/missing.lrc").c_str()) && !lyrics_load(nullptr) && !lyrics_load(""));
  const double times[] = {-1, 1.3, 2.6, 4.99, 5.5, 7.2, 20};
  for (double t : times) {
    text_frame();
    gfx_soft_clear(OTPV_RGB(90, 120, 150));
    lyrics_draw(l, t);
    char name[300];
    snprintf(name, sizeof name, "%s/lyrics_%g.png", out.c_str(), t);
    CHECK(gfx_soft_save_png(name));
  }
  lyrics_free(l);
}

int main(int argc, char** argv) {
  lrc();
  cues();
  ass();
  charsets();
  if (argc > 2) {
    const std::string fonts = argv[1];
    gfx_font_load(GFX_FONT_UI, (fonts + "/ui.ttf").c_str());
    gfx_font_load(GFX_FONT_TITLE, (fonts + "/title.ttf").c_str());
    gfx_font_load(GFX_FONT_ZH, (fonts + "/zh.ttf").c_str());
    ui_font_load_table((fonts + "/faces.bin").c_str());
    pictures(argv[2]);
    text_free();
  }
  printf("%d checks, %d bad\n", g_checks, g_bad);
  return g_bad != 0;
}
