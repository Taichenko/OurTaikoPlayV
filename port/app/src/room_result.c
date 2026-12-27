#include "room_result.h"

#ifdef OTPV_ROOMS

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "draw.h"
#include "lang.h"
#include "room_play.h"

static const char* const PICTURES[] = {"multi/ribbon.png", "multi/crown_clear.png", "multi/crown_fc.png", "multi/crown_dfc.png", "result/score/max_combo_ja.png"};
const char* room_result_picture(int i) { return i >= 0 && i < (int)(sizeof PICTURES / sizeof *PICTURES) ? PICTURES[i] : NULL; }

const char* room_result_place(Plates* ui, int in_room, int stamps_open) {
  if (stamps_open) {
    room_stamps_place(ui, STAMPS_IN_ROOM);
    return "stamp:0";
  }
  plates_text_button(ui, "ok", 320, 92, 960, 930, PLATE_ORANGE, TRC("room", "确定"), 40, 1);
  if (in_room) plates_text_button(ui, "stamps", 300, 92, 330, 930, PLATE_VIOLET, tr("贴图"), 36, 1);
  return "ok";
}

// PlateUi.Counts: numbers after the result screen's words for them, from x on. Upstream lets them run into what stands
// beside; here all of a line are smaller then.
static const float CELLS[][4] = {{13, 250, 42, 49}, {13, 187, 43, 47}, {12, 124, 76, 47}, {8, 63, 123, 47}, {10, 1, 204, 48}};  // from the bottom up
static void draw_word(ResultWord word, float x, float y, float w, float h) {
  const float* c = CELLS[word];
  sel_uv("result/score/max_combo_ja.png", c[0] / 220, (300 - c[1] - c[3]) / 300, (c[0] + c[2]) / 220, (300 - c[1]) / 300, x, y - h / 2, w, h, WHITE);
}

void room_result_word(ResultWord word, float right, float y, float h, float max_w) {
  const float w = fminf(max_w, h * CELLS[word][2] / CELLS[word][3]);
  draw_word(word, right - w, y, w, w * CELLS[word][3] / CELLS[word][2]);
}

typedef struct {
  ResultWord word;
  int count;
} Count;
#define COUNTS_W 320.0f
static float counts_scale(const Count* all, int n, float h, float gap) {
  char number[16];
  float room = -gap;
  for (int i = 0; i < n; ++i) {
    snprintf(number, sizeof number, "%d", all[i].count);
    room += h * CELLS[all[i].word][2] / CELLS[all[i].word][3] + 6 + sel_text_width(h * 0.84f, number) + gap;
  }
  return fminf(1, COUNTS_W / room);
}
static void counts(const Count* all, int n, float x, float y, float h, float gap) {
  char number[16];
  const float k = counts_scale(all, n, h, gap);
  h *= k;
  for (int i = 0; i < n; ++i) {
    const float w = h * CELLS[all[i].word][2] / CELLS[all[i].word][3];
    draw_word(all[i].word, x, y, w, h);
    x += w + 6 * k;
    snprintf(number, sizeof number, "%d", all[i].count);
    plate_label(number, h * 0.84f, x, y - 2, 0, 0, -1);
    x += sel_text_width(h * 0.84f, number) + gap * k;
  }
}

static int stamp_of(const RoomScreen* r, const char* id) {
  for (int i = 0; i < MULTI_MEMBERS; ++i)
    if (r->stamps[i].left > 0 && !strcmp(r->stamps[i].id, id)) return r->stamps[i].stamp;
  return -1;
}

#define FIRST_H 36.0f
#define FIRST_GAP 16.0f
#define SECOND_H 30.0f
#define SECOND_GAP 18.0f
static void counts_of(const MultiPlay* p, Count first[3], Count second[2]) {
  first[0] = (Count){WORD_GOOD, p->good}, first[1] = (Count){WORD_OK, p->ok}, first[2] = (Count){WORD_BAD, p->bad};
  second[0] = (Count){WORD_COMBO, p->max_combo}, second[1] = (Count){WORD_ROLLS, p->drumroll};
}
static float row_height(int players) { return fminf(118, 590.0f / (float)(players > 1 ? players : 1)); }
static const char* award_text(int award) { return award == MULTI_SUPER_STAR ? "SUPER STAR" : award == MULTI_MVP ? "MVP" : ""; }

static void draw_row(const RoomScreen* r, const MultiPlayer* p, float y, float height) {
  static const SliceBorder RIBBON = {48, 0, 48, 0};  // ribbon.png.meta
  const float bar = height - 12, disc = fminf(74, bar - 6);
  const int mine = !strcmp(p->id, r->now->me), two_lines = bar >= 84, stamp = stamp_of(r, p->id);
  Count first[3], second[2];
  counts_of(&p->play, first, second);
  char text[64], picture[256];
  plate_inset(960, y, 1620, bar, mine ? OTPV_RGBA(255, 230, 115, 82) : white_a(0.1f));
  sel_tex("multi/disc.png", 200 - disc / 2, y - disc / 2, disc, disc, room_rank_color(p->rank));
  snprintf(text, sizeof text, "%d", p->rank);
  plate_label(text, disc * 0.52f, 200, y - 2, 0, 1, 0);
  room_face(r, p->avatar, picture, sizeof picture);
  plate_avatar(p->slot, p->name, picture, disc, 290, y);
  plate_label(plate_name(p->name), 34, 344, y - 2, 300, 0, -1);
  if (stamp >= 0 && stamp < ROOM_STAMPS) {
    const float size = fminf(72, bar - 4);
    snprintf(text, sizeof text, "multi/stamps/%d.png", stamp);
    plate_plate(672, y, size + 20, size + 8, PLATE_PAPER);
    plate_icon(text, 672, y - 2, size, size);
  }
  plate_course(p->course, p->level, fminf(72, bar - 8), 770, y);
  room_number(p->play.score, text, sizeof text);
  plate_label(text, 46, 1120, y - 2, 230, 0, 1);
  counts(first, 3, 1146, two_lines ? y - 20 : y, FIRST_H, FIRST_GAP);
  if (two_lines) counts(second, 2, 1146, y + 22, SECOND_H, SECOND_GAP);
  if (p->disconnected) {
    plate_label_in(TRC("ranking", "掉线"), 28, 1530, y - 2, 124, PLATE_ROSE, 1, 0);
  } else if (p->all_good || p->full_combo || p->cleared) {
    plate_icon(p->all_good ? "multi/crown_dfc.png" : p->full_combo ? "multi/crown_fc.png" : "multi/crown_clear.png", 1530, y, 68, 60);
  } else {
    plate_label_in(tr("未过关"), 24, 1530, y - 2, 124, white_a(0.7f), 1, 0);
  }
  if (p->award != MULTI_MVP && p->award != MULTI_SUPER_STAR) return;
  sel_sliced("multi/ribbon.png", 1688 - 86, y - 29, 172, 58, RIBBON, 160, 64, p->award == MULTI_SUPER_STAR ? OTPV_RGB(255, 212, 51) : OTPV_RGB(255, 140, 128));
  plate_label(award_text(p->award), 22, 1688, y - 6, 100, 1, 0);
}

void room_result_draw(const RoomScreen* r) {
  const MultiResult* of = &r->now->result;
  const int n = of->player_count;
  const float height = row_height(n);
  char number[32], text[64];
  gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_RGBA(0, 0, 0, 128));
  plate_panel(960, 540, 1700, 890, WHITE);
  plate_label(tr("结果发表"), 54, 960, 150, 700, 0, 0);
  plate_label_in(of->title, 34, 960, 214, 1100, PLATE_GOLD, 1, 0);
  room_number(of->team_score, number, sizeof number);
  snprintf(text, sizeof text, tr("团队分数 %s"), number);
  plate_label(text, 34, 1760, 150, 480, 0, 1);
  for (int i = 0; i < n; ++i) draw_row(r, &of->players[i], 290 + (float)i * height + height / 2 - 30, height);
  if (r->stamps_open) room_stamps_draw(&r->ui, STAMPS_IN_ROOM);
}

static const char DIGITS[] = "0123456789,";

int room_result_ready(const MultiResult* of) {
  const float bar = row_height(of->player_count) - 12, disc = fminf(74, bar - 6);
  char number[32], text[64];
  room_number(of->team_score, number, sizeof number);
  snprintf(text, sizeof text, tr("团队分数 %s"), number);
  int ready = plate_label_ready(tr("结果发表"), 54, 700, 1) & plate_label_ready(of->title, 34, 1100, 1) & plate_label_ready(text, 34, 480, 1) &
              plate_label_ready(TRC("room", "确定"), 40, 284, 0) & plate_label_ready(tr("贴图"), 36, 264, 0);
  for (int i = 0; i < of->player_count; ++i) {
    const MultiPlayer* p = &of->players[i];
    Count first[3], second[2];
    counts_of(&p->play, first, second);
    snprintf(text, sizeof text, "%d", p->rank);
    ready &= plate_label_ready(text, disc * 0.52f, 0, 0) & plate_avatar_ready(p->name, disc) & plate_label_ready(plate_name(p->name), 34, 300, 1);
    ready &= plate_level_ready(p->level, fminf(72, bar - 8));
    room_number(p->play.score, text, sizeof text);
    ready &= plate_label_ready(text, 46, 230, 1);
    ready &= plate_label_ready(DIGITS, FIRST_H * 0.84f * counts_scale(first, 3, FIRST_H, FIRST_GAP), 0, 1);
    if (bar >= 84) ready &= plate_label_ready(DIGITS, SECOND_H * 0.84f * counts_scale(second, 2, SECOND_H, SECOND_GAP), 0, 1);
    if (p->disconnected) ready &= plate_label_ready(TRC("ranking", "掉线"), 28, 124, 1);
    else if (!p->all_good && !p->full_combo && !p->cleared) ready &= plate_label_ready(tr("未过关"), 24, 124, 1);
    ready &= plate_label_ready(award_text(p->award), 22, 100, 0);
  }
  return ready;
}

void room_result_ahead(const MultiState* s) {
  static MultiResult of;
  if (!s->has_room) return;
  memset(&of, 0, sizeof of);
  snprintf(of.title, sizeof of.title, "%s", s->room.song.title);
  of.player_count = s->room.member_count;
  for (int i = 0; i < of.player_count; ++i) {
    const MultiMember* m = &s->room.members[i];
    MultiPlayer* p = &of.players[i];
    snprintf(p->name, sizeof p->name, "%s", m->name);
    p->rank = i + 1;
    p->award = i ? MULTI_MVP : MULTI_SUPER_STAR;
    p->disconnected = !m->connected;
    for (int k = 0; k < s->room.song.course_count; ++k)
      if (s->room.song.courses[k].course == m->course) p->level = s->room.song.courses[k].level;
  }
  room_result_ready(&of);
  plate_label_ready(DIGITS, 46, 0, 1);
  plate_label_ready(DIGITS, 34, 0, 1);  // the team's
}

#endif  // OTPV_ROOMS
