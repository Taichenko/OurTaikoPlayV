// CourseSelect.Dan (DanSelectScene.cs, DanSelectWidgets.cs, DanIntroView.cs): 段位道場's ribbon of courses, the board
// of the one chosen, the question whether to begin, and the doors this opens with after Entry.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dan_clips.h"
#include "don3d.h"
#include "draw.h"
#include "game_parts.h"
#include "hints.h"
#include "online.h"
#include "skin.h"
#include "text.h"
#include "ui_font.h"

#define ART "dan_select/"
#define BOX ART "yellow_box/"
#define FRAME_MS (1000.0 / 60.0)
#define CHIP_SCALE 0.92f
#define CHIPS 20
#define CHIP_LEFT 220.0
#define CHIP_PITCH 68.0
#define CHIP_DROP 24.0

static double clamp01(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static uint32_t gray(float v, float a) {
  const uint32_t c = (uint32_t)(v * 255 + 0.5f);
  return with_alpha(OTPV_RGB(c, c, c), a);
}
static uint32_t rgba(float r, float g, float b, float a) {
  return with_alpha(OTPV_RGB((uint32_t)(r * 255 + 0.5f), (uint32_t)(g * 255 + 0.5f), (uint32_t)(b * 255 + 0.5f)), a);
}
static void box(float x, float y, float w, float h, uint32_t color) { gfx_rect(DSX(x), DSY(y), DSW(w), DSH(h), color); }

static void numbered(const char* folder, int n, float x, float y, float w, float h, uint32_t tint) {
  char path[96];
  snprintf(path, sizeof path, "%s%d.png", folder, n);
  sel_tex(path, x, y, w, h, tint);
}

// ---------------------------------------------------------------- texts

// DanPlateText: a face's m_AscentLine less its m_DescentLine, in ems, in gfx.h's order.
static const float LINE_EM[GFX_FONT_FACES] = {1.448f, 1.0f, 1.27734375f};

// What VerticalAlignmentOptions.Geometry puts at a box's middle: that of what the characters cover, from the
// middle of the line down, in ems.
static float ink_middle(int face, const char* s) {
  static const float BASE[GFX_FONT_FACES] = {0.436f, 0.38f, 0.3847656f};  // (m_AscentLine + m_DescentLine) / 2
  static struct { uint32_t key; float em; } known[64];
  static int next;
  uint32_t key = 2166136261u ^ (uint32_t)face;
  for (const char* p = s; *p; ++p) key = (key ^ (uint8_t)*p) * 16777619u;
  for (int i = 0; i < 64; ++i)
    if (known[i].key == key) return known[i].em;
  int top = -1000, bottom = 1000;
  for (const char* p = s; *p;) {
    uint32_t c = (uint8_t)*p++;
    if (c >= 0xC0) {
      c &= c < 0xE0 ? 0x1F : c < 0xF0 ? 0x0F : 0x07;
      while ((*p & 0xC0) == 0x80) c = c << 6 | (*p++ & 0x3Fu);
    }
    GfxGlyph g;
    memset(&g, 0, sizeof g);
    const int read = gfx_glyph(0, face, c, 100, 0, 0, &g);
    if (read < 0) return 0;  // the thread that makes the characters reads it; nothing shows of the text before
    if (!read || !g.cover) continue;
    if (-g.top > top) top = -g.top;
    if (-(g.top + g.h) < bottom) bottom = -(g.top + g.h);
    free(g.cover);
  }
  const float em = top <= bottom ? 0 : BASE[face] - (float)(top + bottom) * 0.005f;
  known[next].key = key;
  known[next].em = em;
  next = (next + 1) % 64;
  return em;
}

void dan_text(float x, int side, float y, DanTextAt at, float size, float max_w, uint32_t color, const char* s) {
  const float w = sel_text_width(size, s);
  if (!s[0]) return;
  if (w > max_w) size *= max_w / w;
  const int face = ui_font_pick(s);
  if (at == DAN_TEXT_TOP) y += LINE_EM[face] * 0.5f * size;
  else if (at == DAN_TEXT_BOTTOM) y -= LINE_EM[face] * 0.5f * size;
  else if (at == DAN_TEXT_INK) y -= ink_middle(face, s) * size;
  text_draw(DSX(x - sel_text_width(size, s) * (float)side * 0.5f), DSY(y), size * 0.5f, color, 1, s);
}

float dan_line_pitch(const char* s) { return LINE_EM[ui_font_pick(s)]; }

void dan_draw_vertical(float cx, float cy, float width, float height, float largest, float smallest, float pitch,
                       uint32_t color, int outline, const char* s) {
  char line[32][5];
  int n = 0;
  for (const char* p = s; *p && n < 32;) {
    int len = 1;
    while ((p[len] & 0xC0) == 0x80 && len < 4) ++len;
    memcpy(line[n], p, (size_t)len);
    line[n][len] = 0;
    p += len;
    if (line[n][0] != ' ' && line[n][0] != '\t' && strcmp(line[n], "\xE3\x80\x80")) ++n;
  }
  if (!n) return;
  const int face = ui_font_pick(s);
  float size = fminf(largest, height / ((float)(n - 1) * pitch + LINE_EM[face])), widest = 0;
  for (int i = 0; i < n; ++i) widest = fmaxf(widest, text_width_in(face, 1, line[i]));
  if (widest > 0) size = fminf(size, width / widest);
  size = fmaxf(size, smallest);
  for (int i = 0; i < n; ++i)
    text_draw_in(face, DSX(cx) - text_width_in(face, size * 0.5f, line[i]) * 0.5f,
                 DSY(cy + ((float)i - (float)(n - 1) * 0.5f) * pitch * size), size * 0.5f, color, outline, line[i]);
}

void dan_digits(const char* folder, const char* digits, float left, float y, float pitch, float w, float h, uint32_t tint) {
  for (int i = 0; digits[i]; ++i)
    if (digits[i] != ' ') numbered(folder, digits[i] - '0', left + (float)i * pitch, y, w, h, tint);
}

// ---------------------------------------------------------------- the pages

static const DanPage* page_of(const DanScenes* d) { return &d->pages.pages[d->page]; }
static DanCourse* chosen(const DanScenes* d) {
  const DanPage* page = page_of(d);
  return page->count ? page->courses[d->flow.selected] : NULL;
}
static int playable(const DanCourse* c) { return !c->gaiden && !c->error[0]; }

static int first_shown(int selected, int first, int count) {
  if (count <= CHIPS) return 0;
  if (first > selected) first = selected;
  if (first < selected - CHIPS + 1) first = selected - CHIPS + 1;
  if (first > count - CHIPS) first = count - CHIPS;
  return first < 0 ? 0 : first;
}

static void open_page(DanScenes* d, int page, int selected) {
  d->page = page;
  dan_select_start(&d->flow, page_of(d)->count, selected);
  d->slid_from = d->slid_to = first_shown(d->flow.selected, 0, d->flow.count);
  d->slid_at = -1e12;
  d->risen = d->shown = -1;
}

static int same(const DanCourse* a, const DanCourse* b) {
  return a->server == b->server && !strcmp(a->id, b->id) && !strcmp(a->key, b->key);
}

static void build_pages(OtpvGame* g) {
  DanScenes* d = g->dan;
  char* lists[3] = {NULL, online_dans(1), online_dans(2)};
  dan_free_pages(&d->pages);
  dan_build_pages(&d->pages, g->songs_dir[0] ? g->songs_dir : NULL, (const char* const*)lists, g->songs, g->song_count);
  d->lists_version = online_dans_version();
  d->lang = lang_now();
  free(lists[1]);
  free(lists[2]);
  // Back from a course: its page and chip again.
  if (d->course && d->course->server && d->found) {  // reached by its code
    int known = 0;
    for (int i = 0; i < d->pages.pages[d->course->server].count; ++i) known |= same(d->pages.pages[d->course->server].courses[i], d->course);
    if (!known) dan_insert(&d->pages, d->course->server, d->found, g->songs, g->song_count);
  }
  for (int p = 0; d->course && p < DAN_PAGES; ++p)
    for (int i = 0; i < d->pages.pages[p].count; ++i)
      if (same(d->pages.pages[p].courses[i], d->course)) {
        open_page(d, p, i);
        return;
      }
  open_page(d, 0, 0);
}

void dan_enter_select(OtpvGame* g, int from_entry) {
  OtpvSeat* const seat = &g->seats[0];
  if (!g->dan) g->dan = (DanScenes*)calloc(1, sizeof *g->dan);
  if (!g->dan) {
    switch_scene(g, OTPV_SCREEN_ENTRY);
    return;
  }
  DanScenes* d = g->dan;
  dan_drop_songs(g);
  g->dan_mode = 1;
  g->practice_mode = 0;
  seat->option_open = seat->option_closing = 0;
  g->screen = OTPV_SCREEN_DAN_SELECT;
  g->sel_ms = 0;
  build_pages(g);
  d->intro_full = from_entry;
  d->intro_at = -1;
  d->intro_over = d->intro_sounded = d->music = d->left = 0;
  memset(&d->code, 0, sizeof d->code);
}

void dan_leave_select(OtpvGame* g) {
  OtpvSeat* const seat = &g->seats[0];
  if (!g->dan) return;
  g->dan->rank_max = g->dan->pages.rank_max;
  dan_free_pages(&g->dan->pages);
  seat->option_open = seat->option_closing = 0;
}

void dan_free(OtpvGame* g) {
  if (!g->dan) return;
  dan_drop_songs(g);
  dan_free_pages(&g->dan->pages);
  if (g->dan->course) dan_free_course(g->dan->course);
  free(g->dan->found);
  free(g->dan);
  g->dan = NULL;
  g->dan_mode = 0;
}

// ---------------------------------------------------------------- the doors

#define INTRO_FROM 5
#define INTRO_OPENS 182
#define INTRO_REVEAL 253
#define INTRO_END 262
static const double HITS[5][2] = {{365, 75}, {945, 100}, {1455, 126}, {1945, 153}, {2400, 182}};  // of dan_intro.ogg
#define INTRO_SOUND_MS ((75 - INTRO_FROM) * FRAME_MS - 365)

static double intro_frame(int full, double ms) {
  if (!full) return INTRO_OPENS + ms / FRAME_MS;
  const double t = ms - INTRO_SOUND_MS;
  if (t <= HITS[0][0]) return INTRO_FROM + ms / FRAME_MS;
  for (int i = 1; i < 5; ++i)
    if (t <= HITS[i][0]) return HITS[i - 1][1] + (HITS[i][1] - HITS[i - 1][1]) * (t - HITS[i - 1][0]) / (HITS[i][0] - HITS[i - 1][0]);
  return HITS[4][1] + (t - HITS[4][0]) / FRAME_MS;
}

static void start_music(OtpvGame* g) {
  if (g->dan->music) return;
  g->dan->music = 1;
  sfx(g, OTPV_ACT_SFX_VOICE_DAN_ENTER);
}

static void run_intro(OtpvGame* g) {
  DanScenes* d = g->dan;
  if (d->intro_over) return;
  if (d->intro_at < 0) {
    if (g->cover) return;
    d->intro_at = g->sel_ms;
  }
  if (d->intro_full && !d->intro_sounded && g->sel_ms - d->intro_at >= INTRO_SOUND_MS) {
    d->intro_sounded = 1;
    sfx(g, OTPV_ACT_SFX_DAN_INTRO);
    d->intro_at = g->sel_ms - INTRO_SOUND_MS;  // the doors follow the sound
  }
  const double f = intro_frame(d->intro_full, g->sel_ms - d->intro_at);
  if (f >= INTRO_REVEAL) start_music(g);
  d->intro_over = f >= INTRO_END;
}

static void draw_intro(const OtpvGame* g) {
  static const OtpvLumen* const KANJI[4][4] = {
      {&otpv_dan_kanji0_tx, &otpv_dan_kanji0_ty, &otpv_dan_kanji0_sx, &otpv_dan_kanji0_a},
      {&otpv_dan_kanji1_tx, &otpv_dan_kanji1_ty, &otpv_dan_kanji1_sx, &otpv_dan_kanji1_a},
      {&otpv_dan_kanji2_tx, &otpv_dan_kanji2_ty, &otpv_dan_kanji2_sx, &otpv_dan_kanji2_a},
      {&otpv_dan_kanji3_tx, &otpv_dan_kanji3_ty, &otpv_dan_kanji3_sx, &otpv_dan_kanji3_a}};
  static const float CELL[4][2] = {{1200, 0}, {1600, 0}, {1200, 400}, {1600, 400}};
  static const char SHEET[] = "song_select/dan_transition/background.png";
  const DanScenes* d = g->dan;
  if (d->intro_over) return;
  const float f = (float)intro_frame(d->intro_full, d->intro_at < 0 ? 0 : g->sel_ms - d->intro_at);
  const float s = lumen_sample(&otpv_dan_dojo_s, f, 1), a = lumen_sample(&otpv_dan_dojo_a, f, 0);
  if (a > 0) sel_tex(ART "global/bg.png", 960 - 960 * s, 540 - 540 * s, 1920 * s, 1080 * s, white_a(a));
  const float right = lumen_sample(&otpv_dan_door_r_tx, f, 960), top = lumen_sample(&otpv_dan_door_ty, f, 540) - 540;
  const float width = 1200 * fabsf(lumen_sample(&otpv_dan_door_sx, f, 1));
  const float left = lumen_sample(&otpv_dan_door_l_tx, f, 960) - width;
  sel_uv(SHEET, 0, 0, 0.6f, 1, right, top, width, 1080, WHITE);
  sel_uv(SHEET, 0.6f, 0, 0, 1, left, top, width, 1080, WHITE);
  const float dark = lumen_sample(&otpv_dan_scrim_a, f, 0.5f);
  if (dark > 0) gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, with_alpha(OTPV_RGB(0, 0, 0), dark));
  for (int i = 0; i < 4; ++i) {
    if (f < KANJI[i][0]->first) continue;
    const float alpha = lumen_sample(KANJI[i][3], f, 0), size = 400 * lumen_sample(KANJI[i][2], f, 1);
    if (alpha <= 0) continue;
    sel_uv(SHEET, CELL[i][0] / 2000, CELL[i][1] / 1080, (CELL[i][0] + 400) / 2000, (CELL[i][1] + 400) / 1080,
           lumen_sample(KANJI[i][0], f, 0) - size * 0.5f, lumen_sample(KANJI[i][1], f, 0) - size * 0.5f, size, size, white_a(alpha));
  }
}

// ---------------------------------------------------------------- what a press does

static double slide(const OtpvGame* g) { return clamp01((g->sel_ms - g->dan->slid_at) / DAN_SLIDE_MS); }
static double ribbon(const OtpvGame* g) {
  const DanScenes* d = g->dan;
  return d->slid_from + (d->slid_to - d->slid_from) * slide(g);
}

static int accepts(const OtpvGame* g) { return !g->cover && !g->dan->left && g->dan->intro_over; }

static void ask_code(OtpvGame* g) {
  DanScenes* d = g->dan;
  emit(g, OTPV_ACT_TYPE_KEYWORD, d->code.text, 0, NULL, 0, 0, 0, 0);
}

static void submit_code(OtpvGame* g) {
  DanScenes* d = g->dan;
  if (!d->code.open || d->code.asking) return;
  if (!dan_clean_code(d->code.text, d->code.asked)) {
    snprintf(d->code.message, sizeof d->code.message, "%s", tr("请输入 6 位字母或数字的代码"));
    return;
  }
  if (!online_find_dan(d->page, d->code.asked)) {
    snprintf(d->code.message, sizeof d->code.message, "%s", tr("未连接到服务器"));
    return;
  }
  sfx(g, OTPV_ACT_SFX_OK);
  snprintf(d->code.message, sizeof d->code.message, "%s", tr("搜索中…"));
  d->code.asking = 1;
}

static void poll_code(OtpvGame* g) {
  DanScenes* d = g->dan;
  if (!d->code.asking) return;
  char* text = NULL;
  const int found = online_found_dan(&text);
  if (!found) {
    free(text);
    return;
  }
  d->code.asking = 0;
  int at = -1;
  if (!d->code.open) {
  } else if (found == -1) {
    snprintf(d->code.message, sizeof d->code.message, tr("没有代码为 %s 的段位"), d->code.asked);
  } else if (found < 0) {
    snprintf(d->code.message, sizeof d->code.message, tr("获取失败：%.160s"), text && text[0] ? text : "?");
  } else if ((at = dan_insert(&d->pages, d->page, text, g->songs, g->song_count)) < 0) {
    snprintf(d->code.message, sizeof d->code.message, tr("获取失败：%.160s"), "?");
  } else {
    free(d->found);
    d->found = text;
    text = NULL;
    d->code.open = 0;
    sfx(g, OTPV_ACT_SFX_DAN_CONFIRM_BOX);
    open_page(d, d->page, at);
  }
  free(text);
}

void dan_typed(OtpvGame* g, const char* text) {
  DanScenes* d = g->dan;
  if (!d || !d->code.open || !text) return;
  int n = 0;
  for (const char* p = text; *p && n < 6; ++p) {  // ContentType.Alphanumeric, and capitals
    const char c = *p >= 'a' && *p <= 'z' ? (char)(*p - 32) : *p;
    if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) d->code.text[n++] = c;
  }
  d->code.text[n] = 0;
  submit_code(g);
}

static void close_code(OtpvGame* g) {
  sfx(g, OTPV_ACT_SFX_CANCEL);
  g->dan->code.open = 0;
}

static void press_don(OtpvGame* g) {
  OtpvSeat* const seat = &g->seats[0];
  DanScenes* d = g->dan;
  if (d->flow.phase == DAN_BROWSING) {
    const DanCourse* c = chosen(d);
    if (c && c->gaiden) {
      sfx(g, OTPV_ACT_SFX_OK);
      d->code.open = 1;
      d->code.text[0] = d->code.message[0] = 0;
      ask_code(g);
      return;
    }
    if (!c || !playable(c) || !dan_select_open(&d->flow, g->sel_ms)) {
      sfx(g, OTPV_ACT_SFX_CANCEL);
      return;
    }
    reset_options(g, seat);
    sfx(g, OTPV_ACT_SFX_OK);
    sfx(g, OTPV_ACT_SFX_DAN_CONFIRM_BOX);
    sfx(g, OTPV_ACT_SFX_VOICE_DAN_CONFIRM);
    return;
  }
  switch (dan_select_decide(&d->flow, g->sel_ms)) {
    case DAN_CHOICE_OPTION:
      sfx(g, OTPV_ACT_SFX_OK);
      open_options(g, seat);
      break;
    case DAN_CHOICE_YES:
      sfx(g, OTPV_ACT_SFX_OK);
      d->left = 1;
      if (d->course) dan_free_course(d->course);
      d->course = dan_copy_course(chosen(d));
      dan_begin(g, 0);
      break;
    case DAN_CHOICE_NO: sfx(g, OTPV_ACT_SFX_CANCEL); break;
    default: break;
  }
}

static void press_ka(OtpvGame* g, int delta) {
  DanScenes* d = g->dan;
  if (d->flow.phase != DAN_BROWSING) {
    if (dan_select_choice(&d->flow, delta, g->sel_ms)) sfx(g, OTPV_ACT_SFX_MOVE);
    return;
  }
  const double at = ribbon(g);
  const int before = d->flow.selected;
  if (!dan_select_move(&d->flow, delta, g->sel_ms)) return;
  sfx(g, OTPV_ACT_SFX_MOVE);
  d->slid_from = at;
  d->slid_to = first_shown(d->flow.selected, (int)d->slid_to, d->flow.count);
  d->slid_at = g->sel_ms;
  d->risen = before;
}

static void turn_page(OtpvGame* g, int page) {
  DanScenes* d = g->dan;
  if (d->flow.phase != DAN_BROWSING || page < 0 || page >= DAN_PAGES || page == d->page) return;
  sfx(g, OTPV_ACT_SFX_MOVE);
  open_page(d, page, 0);
}

static void press_back(OtpvGame* g) {
  DanScenes* d = g->dan;
  if (d->code.open) {
    close_code(g);
    return;
  }
  if (!dan_select_back(&d->flow)) return;
  sfx(g, OTPV_ACT_SFX_CANCEL);
  if (d->flow.phase != DAN_LEFT) return;
  d->left = 1;
  switch_scene(g, OTPV_SCREEN_ENTRY);
}

void dan_update_select(OtpvGame* g, float dt_sec, uint32_t pressed) {
  OtpvSeat* const seat = &g->seats[0];
  DanScenes* d = g->dan;
  g->sel_ms += dt_sec * 1000.0;
  run_intro(g);
  poll_code(g);
  // The servers' lists may come only now, where upstream has them before Entry.
  if ((d->lists_version != online_dans_version() || d->lang != lang_now()) && d->flow.phase == DAN_BROWSING && !d->code.open && !d->left) {
    const int page = d->page, at = d->flow.selected;
    build_pages(g);
    if (!d->course) open_page(d, page, at < page_of(d)->count ? at : 0);
  }
  if (accepts(g) && pressed) {
    if (d->flow.phase == DAN_OPTIONS) option_input(g, seat, pressed);
    else if (pressed & OTPV_BTN_CROSS) press_back(g);
    else if (d->code.open) {
      if (pressed & OTPV_BTN_CIRCLE) ask_code(g);
    } else if (pressed & OTPV_BTN_CIRCLE) press_don(g);
    else if (pressed & (OTPV_BTN_LEFT | OTPV_BTN_L)) press_ka(g, -1);
    else if (pressed & (OTPV_BTN_RIGHT | OTPV_BTN_R)) press_ka(g, 1);
    else if (pressed & OTPV_BTN_UP) turn_page(g, d->page - 1);
    else if (pressed & OTPV_BTN_DOWN) turn_page(g, d->page + 1);
  }
  if (g->screen != OTPV_SCREEN_DAN_SELECT) return;
  if (seat->option_open) {
    run_options(seat, dt_sec);
    if (!seat->option_open) d->flow.phase = DAN_CONFIRM;
  }
  if (d->flow.count && d->shown != d->flow.selected) {
    d->shown = d->flow.selected;
    d->shown_at = g->sel_ms;
    const DanCourse* c = chosen(d);
    if (playable(c)) dan_exam_bests(g->dan_path[0] ? g->dan_path : NULL, c, &d->bests);
  }
}

int dan_swipes_select(const OtpvGame* g, int y) {
  return g->screen == OTPV_SCREEN_DAN_SELECT && accepts(g) && g->dan->flow.phase == DAN_BROWSING && !g->dan->code.open && y < 220;
}
void dan_swipe_select(OtpvGame* g, int direction) { press_ka(g, direction); }

static float chip_x(double index, double first) { return (float)(CHIP_LEFT + (index - first) * CHIP_PITCH); }

void dan_tap_select(OtpvGame* g, int x, int y) {
  DanScenes* d = g->dan;
  if (!accepts(g)) return;
  if (d->code.open) {
    if (!panel_hit(x, y, 560, 300, 800, 320)) close_code(g);
    else if (panel_hit(x, y, 720, 400, 480, 80) && !d->code.asking) ask_code(g);
    return;
  }
  if (d->flow.phase == DAN_OPTIONS) {
    option_tap(g, &g->seats[0], x, y);
    return;
  }
  if (d->flow.phase == DAN_CONFIRM) {
    const int choice = panel_hit(x, y, 543, 469, 142, 142)    ? DAN_CHOICE_OPTION
                       : panel_hit(x, y, 680, 469, 344, 136)  ? DAN_CHOICE_YES
                       : panel_hit(x, y, 1018, 469, 344, 136) ? DAN_CHOICE_NO
                                                              : -1;
    if (choice < 0) {
      if (!panel_hit(x, y, 264, 239, 1392, 512)) press_back(g);
    } else if ((int)d->flow.cursor == choice) {
      press_don(g);
    } else if (dan_select_ready(&d->flow, g->sel_ms)) {
      d->flow.cursor = (DanChoice)choice;
      sfx(g, OTPV_ACT_SFX_MOVE);
    }
    return;
  }
  if (panel_hit(x, y, 24, 24, 80, 80)) {
    press_back(g);
    return;
  }
  for (int p = 0; p < DAN_PAGES; ++p)
    if (panel_hit(x, y, 1640, 24 + 48 * (float)p, 240, 40)) {
      turn_page(g, p);
      return;
    }
  const double first = ribbon(g);
  for (int i = 0; i < d->flow.count; ++i) {
    const float cx = chip_x(i, first);
    if (cx <= CHIP_LEFT - CHIP_PITCH || cx >= CHIP_LEFT + CHIPS * CHIP_PITCH) continue;
    if (!panel_hit(x, y, cx - (float)CHIP_PITCH * 0.5f, 15, (float)CHIP_PITCH, 184 * CHIP_SCALE)) continue;
    if (i == d->flow.selected) press_don(g);
    else press_ka(g, i - d->flow.selected);
    return;
  }
}

// ---------------------------------------------------------------- drawing

// DanSelectScene.CursorAlpha
static float pulse(double ms) {
  static const float TABLE[12] = {1.000f, 0.977f, 0.910f, 0.801f, 0.645f, 0.441f, 0.301f, 0.520f, 0.699f, 0.836f, 0.934f, 0.988f};
  const double t = fmod(ms * 0.06, 60) / 5;
  const int i = (int)t;
  const float u = (float)(t - i);
  return TABLE[i % 12] * (1 - u) + TABLE[(i + 1) % 12] * u;
}

static void draw_ribbon(const OtpvGame* g) {
  const DanScenes* d = g->dan;
  const double first = ribbon(g);
  const float t = (float)slide(g);
  text_moving(t < 1);
  for (int i = 0; i < d->flow.count; ++i) {
    const float cx = chip_x(i, first);
    if (cx <= CHIP_LEFT - CHIP_PITCH || cx >= CHIP_LEFT + CHIPS * CHIP_PITCH) continue;
    const DanCourse* c = page_of(d)->courses[i];
    const float y = (float)CHIP_DROP * (i == d->flow.selected ? t : i == d->risen ? 1 - t : 0);
    const int color = c->color < 0 ? 0 : c->color > 6 ? 6 : c->color;
    numbered(ART "box/folder/", color, cx - 44 * CHIP_SCALE, y + 16 * CHIP_SCALE, 88 * CHIP_SCALE, 184 * CHIP_SCALE,
             playable(c) || c->gaiden ? WHITE : gray(0.45f, 1));
    const char* name = c->gaiden || c->rank < 0 ? c->title : dan_rank_name(c->rank);
    dan_draw_vertical(cx, y + (72 + 56) * CHIP_SCALE, 80 * CHIP_SCALE, 112 * CHIP_SCALE, 43 * CHIP_SCALE, 10 * CHIP_SCALE, 1.07f,
                      OTPV_RGB(0, 0, 0), 0, name);
  }
  text_moving(0);
  if (!d->flow.count) return;
  const float cx = chip_x(d->flow.selected, first), drop = (float)CHIP_DROP * t;
  sel_tex(ART "box/cursor.png", cx - 44 * CHIP_SCALE, drop + 16 * CHIP_SCALE, 88 * CHIP_SCALE, 184 * CHIP_SCALE, white_a(pulse(g->sel_ms)));
  const double f = (g->sel_ms - d->slid_at) * 0.06;
  if (f > 60) return;
  const float off = 55 + (float)(f / 60 * 10), a = f <= 30 ? 1 : (float)(1 - (f - 30) / 30), ay = 108 * CHIP_SCALE + drop - 48;
  sel_tex(ART "box/arrow_l.png", cx - off - 40, ay, 80, 96, white_a(a));
  sel_tex(ART "box/arrow_r.png", cx + off - 40, ay, 80, 96, white_a(a));
}

static void draw_yellow_box(double ms) {
  static const char* const PART[3][3] = {{BOX "yellow_box_top_left.png", BOX "yellow_box_top.png", BOX "yellow_box_top_right.png"},
                                         {BOX "yellow_box_left.png", BOX "yellow_box_center.png", BOX "yellow_box_right.png"},
                                         {BOX "yellow_box_bottom_left.png", BOX "yellow_box_bottom.png", BOX "yellow_box_bottom_right.png"}};
  const float p = (float)clamp01(ms / 116.67), q = (float)clamp01((ms - 116.67) / 133.33);
  const float xs[4] = {960 - 630 * p, 960 - 630 * p + 80, 960 + 834 * p, 960 + 834 * p + 80};
  const float ys[4] = {540 - 358 * q, 540 - 358 * q + 80, 540 - 358 * q + 80 + 712 * q, 540 - 358 * q + 160 + 712 * q};
  const float ws[3] = {80, 1384 * p, 80}, hs[3] = {80, 712 * q, 80};
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c)
      if (ws[c] > 0.01f && hs[r] > 0.01f) sel_tex(PART[r][c], xs[c], ys[r], ws[c], hs[r], WHITE);
}

static void draw_song_row(const DanCourse* c, int i, uint32_t tint) {
  static const int BANNER[9] = {0, 0, 1, 2, 3, 4, 5, 6, 7};
  const DanSong* s = &c->songs[i];
  const float y = 110 * (float)i;
  const int found = !c->error[0], genre = found ? s->song.genre_frame : 0;
  numbered(BOX "genre_banner/", BANNER[genre < 0 ? 0 : genre > 8 ? 8 : genre], 412, 234 + y, 1380, 104, tint);
  numbered(BOX "song_label/", i > 2 ? 2 : i, 430, 246 + y, 80, 80, tint);
  numbered(BOX "difficulty/", s->course < 0 ? 0 : s->course > 4 ? 4 : s->course, 528, 242 + y, 80, 56, tint);
  const int level = found ? (int)s->song.courses[s->slot].level : 0;
  if (level > 0) numbered(BOX "difficulty_level/", (level > 11 ? 11 : level) - 1, 538, 287 + y, 72, 36, tint);
  const char* title = s->hidden ? "？？？" : found ? s->song.title : s->title;
  const char* subtitle = s->hidden ? "" : visible_subtitle(found ? s->song.subtitle : s->subtitle);
  dan_text(632, 0, 262 + y, DAN_TEXT_BOTTOM, 22, 1140, tint, subtitle);
  dan_text(632, 0, 292 + y, DAN_TEXT_MIDDLE, 36, 1140, tint, title);
}

static const char* const EXAM[8] = {"exam_gauge", "exam_judgeperfect", "exam_judgegood", "exam_judgebad", "exam_hit", "exam_score", "exam_combo", "exam_roll"};

static void draw_best(const DanScenes* d, const DanExam* e, int exam, int k, float left, float right, float top, uint32_t tint) {
  char value[24];
  snprintf(value, sizeof value, e->type == DAN_GAUGE ? "%d %%" : "%d", d->bests.value[exam][k]);
  dan_text(left + 12, 0, top + 15, DAN_TEXT_MIDDLE, 20, 1000, tint, TRC("dan", "个人最佳"));
  dan_text(right, 2, top + 15, DAN_TEXT_MIDDLE, 26, 1000, tint, value);
}

static void draw_exams(const DanScenes* d, const DanCourse* c, uint32_t tint) {
  char path[96], caption[96];
  sel_tex(BOX "exam_frame.png", 418, 601, 1369, 421, tint);
  sel_tex(BOX "exam_header.png", 420, 568, 410, 37, tint);
  int gauge = -1;
  for (int i = c->exam_count - 1; i >= 0; --i)
    if (c->exams[i].type == DAN_GAUGE) gauge = i;
  if (gauge >= 0) {
    sel_tex(BOX "exam_gauge_box.png", 436, 615, 321, 171, tint);
    sel_tex(BOX "exam_gauge.png", 464, 617, 260, 44, tint);
    dan_caption(&c->exams[gauge], c->exams[gauge].course.red, caption, sizeof caption);
    dan_text(740, 2, 668.5f + 25, DAN_TEXT_INK, 36, 248, tint, caption);
    draw_best(d, &c->exams[gauge], gauge, 0, 450, 740, 668.5f + 64.5f, tint);
  }
  for (int i = 0, row = 0; i < c->exam_count && row < 3; ++i) {
    const DanExam* e = &c->exams[i];
    if (i == gauge) continue;
    const float y = 132 * (float)row++;
    sel_tex(BOX "judge_box.png", 766, 613 + y, 1008, 136, tint);
    for (int k = 0; k < (e->per_song ? c->song_count : 1); ++k) {
      const float x = 327 * (float)k;
      numbered(BOX "exam_seg_label/", e->per_song ? k + 1 : 0, 780 + x, 662 + y, 163, 34, tint);
      DanBorder border;
      if (dan_border(e, e->per_song ? k : -1, &border)) dan_caption(e, border.red, caption, sizeof caption);
      else snprintf(caption, sizeof caption, "―");
      dan_text(1092 + x, 2, 657 + y + 22, DAN_TEXT_INK, 28, 264, tint, caption);
      draw_best(d, e, i, k, 792 + x, 1092 + x, 657 + y + 50, tint);
    }
    snprintf(path, sizeof path, BOX "%s.png", EXAM[e->type]);
    sel_tex(path, 797, 617 + y, 260, 44, tint);
  }
}

static void draw_board(const OtpvGame* g) {
  const DanScenes* d = g->dan;
  if (d->shown < 0 || d->shown >= d->flow.count) return;
  const DanCourse* c = page_of(d)->courses[d->shown];
  const double ms = g->sel_ms - d->shown_at;
  draw_yellow_box(ms);
  const float a = (float)clamp01((ms - 266.67) / 116.67);
  if (a <= 0) return;
  const uint32_t tint = white_a(a);
  sel_tex(BOX "total_notes_bg.png", 330, 182, 1544, 872, tint);
  numbered(BOX "frame/", c->color < 0 ? 0 : c->color > 6 ? 6 : c->color, 117, 171, 280, 560, tint);
  dan_draw_vertical(257.5f, 450, 200, 440, 96, 36, 1.35f, tint, 1, c->title);
  if (!c->gaiden)
    for (int i = 0; i < c->song_count; ++i) draw_song_row(c, i, tint);
  if (playable(c)) draw_exams(d, c, tint);
  else if (c->gaiden) {
    const float line = 36 * LINE_EM[GFX_FONT_UI] * 0.5f;
    sel_text_fit(1102, 760 - line, 36, 1300, tint, 1, tr("输入段位代码，可以挑战列表中没有的段位。"));
    hint_text(HINT_CIRCLE, 1102, 760 + line, 36, tint, 1, tr("输入代码"));
  } else {
    const float lines = ceilf(sel_text_width(36, c->error) / 1300);
    panel_text_wrap(1102, 760 - 23 * lines, 36, 1300, tint, 1, c->error);
  }
}

static void draw_confirm(const OtpvGame* g) {
  const DanScenes* d = g->dan;
  if (d->flow.phase == DAN_BROWSING || d->flow.phase == DAN_LEFT) return;
  const float a = (float)clamp01((g->sel_ms - d->flow.confirm_at - 183.33) / 183.33);
  if (a <= 0) return;
  const uint32_t tint = white_a(a), glow = white_a(a * pulse(g->sel_ms));
  const DanChoice at = d->flow.cursor;
  gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, with_alpha(OTPV_RGB(0, 0, 0), 0.5f * a));
  sel_tex(ART "confirm_box/bg.png", 264, 239, 1392, 512, tint);
  sel_tex(ART "confirm_box/confirmation_text.png", 641, 377, 647, 69, tint);
  for (int k = 0; k < 2; ++k) {
    const float x = k ? 1018 : 680;
    const int on = at == (k ? DAN_CHOICE_NO : DAN_CHOICE_YES);
    sel_tex(ART "confirm_box/selection_box.png", x, 469, 344, 136, tint);
    if (on) sel_tex(ART "confirm_box/selection_box_highlight.png", x, 469, 344, 136, glow);
    if (on) sel_tex(ART "confirm_box/selection_box_outline.png", x, 469, 344, 136, tint);
  }
  sel_tex(ART "confirm_box/yes.png", 779, 519, 145, 35, tint);
  sel_tex(ART "confirm_box/no.png", 1103, 519, 173, 35, tint);
  if (at == DAN_CHOICE_OPTION) sel_tex(ART "confirm_box/option_highlight.png", 543, 469, 142, 142, glow);
  sel_tex(ART "confirm_box/option.png", 565, 492, 98, 96, tint);
}

// A bar 8 thick with round ends, its middle at (cx, cy).
static void arrow_bar(float cx, float cy, float length, float degrees, uint32_t ink) {
  const float dx = cosf(degrees * 0.0174532925f) * (length - 8) * 0.5f, dy = sinf(degrees * 0.0174532925f) * (length - 8) * 0.5f;
  panel_stroke(cx - dx, cy - dy, length - 8, 8, degrees, ink);
  panel_dot(cx - dx, cy - dy, 8, 8, ink);
  panel_dot(cx + dx, cy + dy, 8, 8, ink);
}

// RoundButton.DrawBack, 80 across
static void draw_back_button(const OtpvGame* g) {
  const int down = g->pointer.down && panel_hit(g->pointer.x, g->pointer.y, 24, 24, 80, 80);
  const float cx = 64, cy = 64 + (down ? 4 : 0);
  const uint32_t ink = OTPV_RGB(0x1A, 0x1A, 0x1A);
  panel_dot(cx, 69, 80, 80, OTPV_RGBA(0, 0, 0, 89));
  panel_dot(cx, cy, 80, 80, ink);
  panel_dot(cx, cy, 70, 70, down ? OTPV_RGB(0xFF, 0xE9, 0x4D) : WHITE);
  arrow_bar(cx, cy, 44, 0, ink);
  arrow_bar(cx - 10, cy - 8, 30.6f, -45, ink);
  arrow_bar(cx - 10, cy + 8, 30.6f, 45, ink);
}

static void draw_code(const OtpvGame* g) {
  const DanScenes* d = g->dan;
  if (!d->code.open) return;
  char title[80];
  gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_RGBA(0, 0, 0, 153));
  box(560, 300, 800, 320, rgba(0.08f, 0.08f, 0.1f, 0.96f));
  snprintf(title, sizeof title, tr("输入%s的段位代码"), dan_page_title(d->page));
  sel_text_c(960, 349, 36, WHITE, 1, title);
  box(720, 400, 480, 80, white_a(0.95f));
  // TMP's characterSpacing is hundredths of an em
  text_draw_spaced(DSX(960), DSY(440), 20, 4, d->code.text[0] ? gray(0.1f, 1) : gray(0.5f, 1), 0, d->code.text[0] ? d->code.text : "ABC123");
  sel_text_fit(960, 520, 24, 780, WHITE, 1, d->code.message);
  sel_text_c(960, 570, 22, white_a(0.6f), 1, tr("○ 输入代码　× 返回"));
}

void dan_draw_select(const OtpvGame* g) {
  const OtpvSeat* const seat = &g->seats[0];
  const DanScenes* d = g->dan;
  gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_RGB(0, 0, 0));
  if (!d) return;
  if (!d->intro_over && (d->intro_at < 0 || intro_frame(d->intro_full, g->sel_ms - d->intro_at) < INTRO_REVEAL)) {
    draw_intro(g);  // its pictures hide all the rest
    return;
  }
  sel_tex(ART "global/bg.png", 0, 0, 1920, 1080, WHITE);
  if (d->flow.count) draw_board(g);
  else {
    const float line = 40 * LINE_EM[GFX_FONT_UI] * 0.5f;
    sel_text_c(960, 560 - line, 40, WHITE, 1, tr("没有段位"));
    sel_text_c(960, 560 + line, 40, WHITE, 1, tr("请把 .otdan.json 放进歌曲文件夹的 Dan/ 中"));
  }
  draw_ribbon(g);
  player_tag(g, 14, 908, 1);
  don3d_draw();
  draw_confirm(g);
  if (seat->option_open) draw_option_panel(g, seat);
  for (int p = 0; p < DAN_PAGES; ++p) {
    const float y = 24 + 48 * (float)p;
    const int on = p == d->page;
    box(1640, y, 240, 40, on ? rgba(0.1f, 0.45f, 0.3f, 0.9f) : OTPV_RGBA(0, 0, 0, 140));
    sel_text_c(1760, y + 20, 26, white_a(on ? 1 : 0.55f), 1, dan_page_title(p));
  }
  draw_back_button(g);
  draw_code(g);
  draw_intro(g);
}
