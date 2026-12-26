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
static void counts(const Count* all, int n, float x, float y, float h, float gap, float max_w) {
  char number[16];
  float room = -gap;
  for (int i = 0; i < n; ++i) {
    snprintf(number, sizeof number, "%d", all[i].count);
    room += h * CELLS[all[i].word][2] / CELLS[all[i].word][3] + 6 + sel_text_width(h * 0.84f, number) + gap;
  }
  const float k = fminf(1, max_w / room);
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

static void draw_row(const RoomScreen* r, const MultiPlayer* p, float y, float height) {
  static const SliceBorder RIBBON = {48, 0, 48, 0};  // ribbon.png.meta
  const float bar = height - 12, disc = fminf(74, bar - 6);
  const int mine = !strcmp(p->id, r->now->me), two_lines = bar >= 84, stamp = stamp_of(r, p->id);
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
  counts((const Count[]){{WORD_GOOD, p->play.good}, {WORD_OK, p->play.ok}, {WORD_BAD, p->play.bad}}, 3, 1146, two_lines ? y - 20 : y, 36, 16, 320);
  if (two_lines) counts((const Count[]){{WORD_COMBO, p->play.max_combo}, {WORD_ROLLS, p->play.drumroll}}, 2, 1146, y + 22, 30, 18, 320);
  if (p->disconnected) {
    plate_label_in(TRC("ranking", "掉线"), 28, 1530, y - 2, 124, PLATE_ROSE, 1, 0);
  } else if (p->all_good || p->full_combo || p->cleared) {
    plate_icon(p->all_good ? "multi/crown_dfc.png" : p->full_combo ? "multi/crown_fc.png" : "multi/crown_clear.png", 1530, y, 68, 60);
  } else {
    plate_label_in(tr("未过关"), 24, 1530, y - 2, 124, white_a(0.7f), 1, 0);
  }
  if (p->award != MULTI_MVP && p->award != MULTI_SUPER_STAR) return;
  sel_sliced("multi/ribbon.png", 1688 - 86, y - 29, 172, 58, RIBBON, 160, 64, p->award == MULTI_SUPER_STAR ? OTPV_RGB(255, 212, 51) : OTPV_RGB(255, 140, 128));
  plate_label(p->award == MULTI_SUPER_STAR ? "SUPER STAR" : "MVP", 22, 1688, y - 6, 100, 1, 0);
}

void room_result_draw(const RoomScreen* r) {
  const MultiResult* of = &r->now->result;
  const int n = of->player_count;
  const float height = fminf(118, 590.0f / (float)(n > 1 ? n : 1));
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

#endif  // OTPV_ROOMS
